// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "share.h"
// No pipes, pointers or callback addresses cross the x86/x64 boundary.
// One MIDI client and one physical USB owner per interactive user session.
// The audio callback never waits on these objects.
namespace midi0404 {
using share0404::Handle;
using share0404::Lock;
constexpr unsigned packet=512, capacity=16384;
struct Queue {
    unsigned pos,used;
    UCHAR bytes[capacity];
    bool append(const UCHAR* src,unsigned count){
        if(!count || count%4 || count>capacity || used>capacity-count || pos>=capacity)return false;
        for(unsigned j=0;j<count;j++)bytes[(pos+used+j)%capacity]=src[j];
        used+=count;
        return true;
    }
    unsigned take(UCHAR* dest,unsigned count){
        if(pos>=capacity || used>capacity || used%4 || count%4)return 0;
        count=(std::min)(count,used);
        for(unsigned j=0;j<count;j++){
            dest[j]=bytes[pos];bytes[pos]=0;pos=(pos+1)%capacity;
        }
        used-=count;return count;
    }
};
struct Page {
    DWORD generation,online,request,completion,len,loss,received,sent;
    Queue in;
    UCHAR out[packet];
    void clear(){
        online=0;len=0;completion=request;
        SecureZeroMemory(&in,sizeof in);SecureZeroMemory(out,sizeof out);
    }
    DWORD next(){
        clear();if(!++generation)++generation;
        return generation;
    }
};
static_assert(sizeof(Page)==16936,"Stable MIDI IPC");
struct Guard {
    HANDLE mutex;
    explicit Guard(HANDLE h):mutex(h){
        const auto rc=WaitForSingleObject(h,200);
        if(rc!=WAIT_OBJECT_0 && rc!=WAIT_ABANDONED)throw std::runtime_error("MIDI lock");
    }
    ~Guard(){ReleaseMutex(mutex);}
};
struct Names {
    share0404::Access a;
    std::wstring name;
    explicit Names(const std::wstring& suffix=L"midi.1."):name(a.name+suffix){}
    HANDLE mutex(const wchar_t* key){return CreateMutexW(&a.sa,FALSE,(name+key).c_str());}
    HANDLE event(const wchar_t* key,bool manual=false){return CreateEventW(&a.sa,manual,FALSE,(name+key).c_str());}
};
// The MIDI-only worker releases the device as soon as an audio owner or
// idle control-panel request arrives. Audio streaming itself has priority.
struct Gate {
    Lock usb;
    Handle yield;
    explicit Gate(Names& n){
        usb.h.set(n.mutex(L"usb"));
        yield.set(n.event(L"yield"));
    }
    void priority(){
        if(!usb.acquire()){
            SetEvent(yield.value);
            if(!usb.acquire(500))throw std::runtime_error("USB owner busy");
        }
    }
};
struct Priority {
    Names names;
    Gate gate;
    Priority():gate(names){gate.priority();}
};
struct Channel {
    Handle map,mutex,enable,rx,tx,done;
    Lock bridge;
    Page* p=nullptr;
    explicit Channel(Names& n){
        bridge.h.set(n.mutex(L"bridge"));
        mutex.set(n.mutex(L"data"));
        enable.set(n.event(L"enable",true));
        rx.set(n.event(L"rx"));tx.set(n.event(L"tx"));done.set(n.event(L"done"));
        map.set(CreateFileMappingW(INVALID_HANDLE_VALUE,&n.a.sa,PAGE_READWRITE,0,sizeof(Page),(n.name+L"page").c_str()));
        p=static_cast<Page*>(MapViewOfFile(map.value,FILE_MAP_WRITE,0,0,sizeof(Page)));
        if(!p)throw std::runtime_error("MIDI map");
    }
    ~Channel(){if(p)UnmapViewOfFile(p);}
    Channel(const Channel&)=delete;
    bool active(){
        if(WaitForSingleObject(enable.value,0)!=WAIT_OBJECT_0)return false;
        // A crashed bridge abandons its lifetime mutex. Do not retain its
        // USB interface, outgoing messages or input backlog.
        const auto rc=WaitForSingleObject(bridge.h.value,0);
        if(rc==WAIT_TIMEOUT)return true;
        if(rc==WAIT_OBJECT_0 || rc==WAIT_ABANDONED){
            ResetEvent(enable.value);
            ReleaseMutex(bridge.h.value);
        }
        return false;
    }
    void start(){
        if(!bridge.acquire())throw std::runtime_error("MIDI bridge in use");
        Guard g(mutex.value);p->next();p->loss=p->received=p->sent=0;SetEvent(enable.value);
    }
    void stop(){
        Guard g(mutex.value);ResetEvent(enable.value);p->next();
        SetEvent(rx.value);SetEvent(done.value);SetEvent(tx.value);
    }
    int status(DWORD* counts){
        if(!active())return 0;
        Guard g(mutex.value);
        counts[0]=p->received;counts[1]=p->sent;counts[2]=p->loss;
        return p->online?2:1;
    }
    unsigned read(UCHAR* data,unsigned bytes){
        if(bytes>packet || !bytes || bytes%4)return 0;
        for(int pass=0;pass<2;pass++){
            {Guard g(mutex.value);
             if(p->online){
                 unsigned got=p->in.take(data,bytes);
                 if(got)return got;
             }}
            if(!pass)WaitForSingleObject(rx.value,20);
        }
        return 0;
    }
    // Called in endpoint order. Success means that WinUSB completed this
    // batch, not merely that the producer copied it into shared memory.
    bool write(const UCHAR* data,unsigned bytes){
        if(!bytes || bytes>packet || bytes%4)return false;
        DWORD gen,seq;
        {
            Guard g(mutex.value);
            if(!p->online || p->request!=p->completion)return false;
            gen=p->generation;seq=++p->request;
            memcpy(p->out,data,bytes);p->len=bytes;
        }
        SetEvent(tx.value);
        auto before=GetTickCount();
        for(;;){
            WaitForSingleObject(done.value,20);
            Guard g(mutex.value);
            if(gen!=p->generation || !p->online)return false;
            if(seq==p->completion)return true;
            if(GetTickCount()-before>=1500){p->next();return false;}
        }
    }
};
struct Epoch {
    Channel& c;
    DWORD gen;
    explicit Epoch(Channel& link):c(link){
        Guard g(c.mutex.value);
        gen=c.p->next();c.p->online=1;
    }
    ~Epoch(){
        try{
            Guard g(c.mutex.value);
            if(c.p->generation==gen)c.p->clear();
            SetEvent(c.done.value);SetEvent(c.rx.value);
        }catch(...){}
    }
    bool live()const{return c.p->generation==gen && c.p->online!=0;} // with guard
    bool current(){Guard g(c.mutex.value);return live();}
    bool input(const UCHAR* data,unsigned count){
        Guard g(c.mutex.value);
        if(!live())return false;
        if(count){
            if(!c.p->in.append(data,count))++c.p->loss;
            else {
                for(unsigned i=0;i<count;i+=4)if(data[i]>=2 && data[i]<=15)++c.p->received;
                SetEvent(c.rx.value);
            }
        }
        return true;
    }
    unsigned output(UCHAR* data,DWORD& seq){
        Guard g(c.mutex.value);
        if(!live())return 0;
        if(c.p->request==c.p->completion)return 0;
        unsigned len=c.p->len;
        if(!len || len>packet || len%4)throw std::runtime_error("Invalid MIDI transfer");
        seq=c.p->request;
        memcpy(data,c.p->out,len);
        return len;
    }
    void confirm(DWORD seq){
        Guard g(c.mutex.value);
        if(!live() || c.p->request!=seq)return;
        c.p->sent+=c.p->len/4;
        c.p->completion=seq;c.p->len=0;
        SecureZeroMemory(c.p->out,sizeof c.p->out);SetEvent(c.done.value);
    }
};
}
