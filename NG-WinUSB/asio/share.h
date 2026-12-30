// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "contract.h"
#include <cstring>
#include <stdexcept>
#include <algorithm>
#include <string>
#include <sddl.h>
#pragma comment(lib,"advapi32.lib")

// Same signed-in user, same interactive session. No shared pointers, handles,
// toolchain-dependent atomics or variable-length records in the wire format.
namespace share0404 {
constexpr unsigned block=128, bytes=block*6, capacity=16;
inline LONG read(volatile LONG& v){return InterlockedCompareExchange(&v,0,0);}
struct Record {LONG generation, listener; unsigned char data[bytes];};
struct Ring {
    volatile LONG write, take;
    Record slots[capacity];
    unsigned count() {return unsigned(read(write))-unsigned(read(take));}
    bool send(LONG gen,LONG id,const unsigned char* src){
        auto index=unsigned(read(write));
        if(index-unsigned(read(take))>=capacity)return false;
        auto& r=slots[index%capacity];
        r.generation=gen;r.listener=id;
        memcpy(r.data,src,bytes);
        InterlockedIncrement(&write);
        return true;
    }
    bool receive(LONG gen,LONG id,unsigned char* dst){
        for(unsigned n=0;n<capacity;n++){
            auto index=unsigned(read(take));
            if(index==unsigned(read(write)))return false;
            auto& r=slots[index%capacity];
            bool current=r.generation==gen && r.listener==id;
            if(current)memcpy(dst,r.data,bytes);
            SecureZeroMemory(&r,sizeof r);
            InterlockedIncrement(&take);
            if(current)return true;
        }
        return false;
    }
};
struct Shared {
    volatile LONG serial, generation, listener, rate;
    Ring input, output;
    LONG next(){
        LONG v=InterlockedIncrement(&serial);
        return v?v:InterlockedIncrement(&serial);
    }
};
static_assert(sizeof(Shared)==32+2*capacity*(bytes+8),"fixed ABI");
inline int unpack(const unsigned char* p){
    int u=p[0]|(p[1]<<8)|(p[2]<<16);
    return (u^0x800000)-0x800000;
}
inline void mix(unsigned char* a,const unsigned char* b,unsigned len,ShareStats& s){
    for(unsigned j=0;j<len;j+=3){
        int sum=unpack(a+j)+unpack(b+j);
        int x=std::clamp(sum,-8388608,8388607);
        s.clipped+=x!=sum;
        unsigned u=unsigned(x);
        a[j]=static_cast<unsigned char>(u);
        a[j+1]=static_cast<unsigned char>(u>>8);
        a[j+2]=static_cast<unsigned char>(u>>16);
    }
}

struct Handle {
    HANDLE value=nullptr;
    ~Handle(){if(value)CloseHandle(value);}
    void set(HANDLE h){if(!h)throw std::runtime_error("0404 shared object");value=h;}
};
struct Lock {
    Handle h; bool held=false;
    bool acquire(DWORD wait=0){
        if(held)return true;
        DWORD rc=WaitForSingleObject(h.value,wait);
        if(rc==WAIT_FAILED)throw std::runtime_error("0404 mutex");
        return held=(rc==WAIT_OBJECT_0 || rc==WAIT_ABANDONED);
    }
    void release(){if(held){ReleaseMutex(h.value);held=false;}}
    ~Lock(){release();}
};
struct Access {
    SECURITY_ATTRIBUTES sa{sizeof sa,nullptr,FALSE};
    std::wstring name;
    Access(){
        Handle token;
        HANDLE t=nullptr;
        if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&t))throw std::runtime_error("process token");
        token.set(t);
        alignas(TOKEN_USER) unsigned char storage[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE]{};
        DWORD len=0;
        LPWSTR p=nullptr;
        if(!GetTokenInformation(t,TokenUser,storage,sizeof storage,&len) ||
           !ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(storage)->User.Sid,&p))
            throw std::runtime_error("0404 user identity");
        std::wstring sid(p);LocalFree(p);
        name=L"Local\\Emu0404.NG.3."+sid+L".";
        auto acl=L"D:P(A;;GA;;;"+sid+L")";
        if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(acl.c_str(),SDDL_REVISION_1,
                &sa.lpSecurityDescriptor,nullptr))throw std::runtime_error("0404 local ACL");
    }
    ~Access(){LocalFree(sa.lpSecurityDescriptor);}
};
struct Link {
    Lock primary, bridge, usb;
    Handle mapping, tick;
    Shared* mem=nullptr;
    ShareStats& stats;
    LONG gen=0,id=0,peer=0;
    unsigned filled=0,pos=bytes;
    bool running=false;
    unsigned char captured[bytes]{},render[bytes]{};
    explicit Link(ShareStats& s):stats(s){
        Access a;
        auto mutex=[&](Lock& m,const wchar_t* n){
            m.h.set(CreateMutexW(&a.sa,FALSE,(a.name+n).c_str()));
        };
        mutex(primary,L"asio");mutex(bridge,L"wdm");mutex(usb,L"usb");
        tick.set(CreateEventW(&a.sa,FALSE,FALSE,(a.name+L"tick").c_str()));
        mapping.set(CreateFileMappingW(INVALID_HANDLE_VALUE,&a.sa,PAGE_READWRITE,0,sizeof(Shared),(a.name+L"pcm").c_str()));
        mem=static_cast<Shared*>(MapViewOfFile(mapping.value,FILE_MAP_READ|FILE_MAP_WRITE,0,0,sizeof(Shared)));
        if(!mem)throw std::runtime_error("0404 map view");
    }
    Link(const Link&)=delete;
    ~Link(){
        if(gen){InterlockedExchange(&mem->generation,0);SetEvent(tick.value);}
        if(id)InterlockedExchange(&mem->listener,0);
        // Consumed records are scrubbed in receive(). The pagefile-backed
        // section is released when the last participant leaves.
        SecureZeroMemory(captured,sizeof captured);SecureZeroMemory(render,sizeof render);
        UnmapViewOfFile(mem);
    }
    bool requested(){
        if(!primary.acquire())return true;
        primary.release();return false;
    }
    void publish(unsigned rate){
        gen=mem->next();
        InterlockedExchange(&mem->rate,LONG(rate));
        InterlockedExchange(&mem->generation,gen);
        SetEvent(tick.value);
    }
    // Called in the ASIO USB pump before every new transmission. No wait,
    // resampling, heap allocation or system audio call on the DAW path.
    void capture(const unsigned char* p,unsigned length){
        const auto who=read(mem->listener);
        if(who!=peer){
            peer=who;filled=0;pos=bytes;running=false;
        }
        if(!peer)return;
        while(length){
            unsigned n=(std::min)(bytes-filled,length);
            memcpy(captured+filled,p,n);
            filled+=n;p+=n;length-=n;
            if(filled==bytes){
                if(mem->input.send(gen,peer,captured)){++stats.sent;SetEvent(tick.value);}
                else ++stats.drop;
                filled=0;
            }
        }
    }
    void playback(unsigned char* p,unsigned length){
        if(!peer || peer!=read(mem->listener))return;
        while(length){
            if(pos==bytes){
                if(!running && mem->output.count()<3)return;
                if(!mem->output.receive(gen,peer,render)){
                    if(running)++stats.starve;
                    running=false;return;
                }
                pos=0;running=true;++stats.received;
            }
            unsigned n=(std::min)(bytes-pos,length);
            mix(p,render+pos,n,stats);
            pos+=n;p+=n;length-=n;
        }
    }
};
} // namespace share0404
