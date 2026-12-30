// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "install_path.h"
#include "share.h"
#include "session.h"
#include "lifecycle.h"
#include <array>
#include <memory>
#include <cwchar>
namespace multi0404 {
using share0404::read;
using share0404::Handle;
using share0404::Lock;
constexpr unsigned clients=5, block=128, capacity=32, history=4096;
constexpr unsigned preroll=48;
// Exclude the two ASIO periods before USB rendering. Never import another
// machine's loopback value. Fall back to the configured software queues.
inline unsigned tapOffset(long measured){
    constexpr unsigned estimate=(depth+fifoMs)*48+2*block;
    if(measured<=long(2*block) || measured>=long(history+block))return estimate;
    return unsigned(measured)-2*block;
}
struct Input {
    LONG token;
    unsigned seq, run, packets, lost, feedback, late, drop, clips, peers;
    int32_t pcm[block][4];
};
struct Output {
    LONG token;
    unsigned seq;
    int32_t pcm[block][2];
};
// One writer, one reader. A full ring never overwrites an unread block.
// Only the reader discards stale entries. All IPC sizes are constant.
template<class T> struct Queue {
    volatile LONG w,r;
    T records[capacity];
    bool put(const T& item){
        unsigned head=unsigned(read(w));
        if(head-unsigned(read(r))>=capacity)return false;
        records[head%capacity]=item; InterlockedIncrement(&w);return true;
    }
    void discard(){InterlockedExchange(&r,read(w));}
    bool pop(T& dst){
        unsigned tail=unsigned(read(r));
        if(tail==unsigned(read(w)))return false;
        T& item=records[tail%capacity];
        dst=item;SecureZeroMemory(&item,sizeof item);
        InterlockedIncrement(&r);return true;
    }
};
struct Port {
    volatile LONG requested, periods;
    Queue<Input> in;
    Queue<Output> out;
};
struct Bus {
    volatile LONG counter;
    Port ports[clients];
    LONG next(){LONG t=InterlockedIncrement(&counter);return t?t:InterlockedIncrement(&counter);}
};
static_assert(sizeof(Input)==2088 && sizeof(Output)==1032 && sizeof(Port)==99864 && sizeof(Bus)==499324);
struct Objects {
    Handle map,tick[clients];
    Lock owner[clients],leader,exclusive,usb;
    Bus* bus=nullptr;
    explicit Objects(const std::wstring& suffix=L"v4.1."){
        share0404::Access a;
        auto name=a.name+suffix;
        auto mutex=[&](Lock& m,const std::wstring& n){m.h.set(CreateMutexW(&a.sa,FALSE,(name+n).c_str()));};
        mutex(leader,L"leader");mutex(exclusive,L"exclusive");mutex(usb,L"usb");
        for(unsigned i=0;i<clients;i++){
            mutex(owner[i],L"port"+std::to_wstring(i));
            tick[i].set(CreateEventW(&a.sa,FALSE,FALSE,(name+L"clock"+std::to_wstring(i)).c_str()));
        }
        map.set(CreateFileMappingW(INVALID_HANDLE_VALUE,&a.sa,PAGE_READWRITE,0,sizeof(Bus),(name+L"audio").c_str()));
        bus=static_cast<Bus*>(MapViewOfFile(map.value,FILE_MAP_READ|FILE_MAP_WRITE,0,0,sizeof(Bus)));
        if(!bus)throw std::runtime_error("MapViewOfFile v4");
    }
    Objects(const Objects&)=delete;
    ~Objects(){UnmapViewOfFile(bus);}
    bool busy(Lock& l){
        if(!l.acquire())return true;
        l.release();return false;
    }
};

#ifndef EMU_HUB
// The installed x86 and x64 drivers use the same fixed x64 binary.
// Private builds use their own adjacent test helper, never the PATH.
static void launch(){
    HMODULE mod=nullptr;
    wchar_t file[MAX_PATH]{};
    static const wchar_t anchor[]=L"0404v4";
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
          anchor,&mod) || !GetModuleFileNameW(mod,file,MAX_PATH))throw std::runtime_error("ASIO path");
    const auto dir=location0404::tools(file);
    const auto path=dir+L"\\emu0404_hub.exe";
    STARTUPINFOW si{};si.cb=sizeof si;si.dwFlags=STARTF_USESHOWWINDOW;si.wShowWindow=SW_HIDE;
    PROCESS_INFORMATION pi{};
    if(!CreateProcessW(path.c_str(),nullptr,nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                       nullptr,dir.c_str(),&si,&pi))throw std::runtime_error("Cannot launch E-MU 0404 engine");
    CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
}
struct Lease {
    Port& port;
    LONG token;
    ~Lease(){InterlockedCompareExchange(&port.requested,0,token);}
};
static void client(EmusbkEngine& s,Objects& o,void (*spawn)()=launch){
    unsigned index=s.bridge?0:1;
    unsigned end=s.bridge?1:clients;
    while(index<end && !o.owner[index].acquire(1))++index;
    if(index>=end)throw std::runtime_error("No free E-MU client slot");
#ifdef EMU_PANEL
    if(spawn==launch)s.health.start(int(index),s.bridge?1:studioDriver?3:2,s.frames);
    health::End closeHealth{s.health};
    s.mix.start(s.prefs,index);
    struct ReleaseMix {routing::Mix& ref;~ReleaseMix(){ref.stop();}} cleanup{s.mix};
#endif
    Port& p=o.bus->ports[index];
    const unsigned periods=s.frames/block;
    if(!periods || periods>8 || !s.blockIO)throw std::runtime_error("Invalid ASIO block size");
    LONG token=o.bus->next();
    Lease lease{p,token};
    InterlockedExchange(&p.requested,0);
    p.in.discard();
    InterlockedExchange(&p.periods,LONG(periods));
    InterlockedExchange(&p.requested,token);
    if(o.busy(o.exclusive))throw std::runtime_error("Other sample rate in use");
    if(!o.busy(o.leader))spawn();
    HANDLE wait[]={s.stop,o.tick[index].value,s.watch?s.watch->wake:nullptr};
    Input in{},first{};
    int32_t inputs[1024*4]{},outputs[1024*2]{};
    unsigned pending=0,base=0;
    bool rejoining=false;
    ULONGLONG start=life0404::awakeMillis(),last=start,retry=start+550;
    auto resync=[&](){
        ++s.stats.overruns;
        if(s.notifyResync)s.notifyResync(5,0,nullptr,nullptr);
        else if(s.notifyHost)s.notifyHost(15,0,nullptr,nullptr);
    };
    AudioTask task(true);
    while(WaitForSingleObject(s.stop,0)!=WAIT_OBJECT_0){
        if(s.watch && s.watch->invalid()){
            if(!s.armed || s.bridge)throw std::runtime_error("USB device or power state changed");
            // Revoke the old writer immediately. A new lease rejects late
            // completions even if the previous hub has not finished draining.
            InterlockedExchange(&p.requested,0);
            p.in.discard();
            s.stats.missing+=uint64_t(pending)*block;
            s.health.event(health::detached,pending*block);
            pending=0;
            if(!s.watch->resume(s.stop))break;
            if(s.resetAudio)s.resetAudio(s.driver);
            lease.token=token=o.bus->next();
            p.in.discard();
            InterlockedExchange(&p.requested,token);
            rejoining=true;last=life0404::awakeMillis();retry=last+250;
            if(!o.busy(o.leader) && !o.busy(o.exclusive))spawn();
            ++s.shared.handoffs;
            s.health.event(health::restart);
            resync();
            continue;
        }
        // Never run an entire queue of stale callbacks after a long host
        // stall. Only this slot's consumer may advance the capture cursor.
        if(!s.bridge && s.armed && unsigned(read(p.in.w))-unsigned(read(p.in.r))>=capacity){
            p.in.discard();
            last=life0404::awakeMillis();
        }
        if(!p.in.pop(in)){
            auto now=life0404::awakeMillis();
            if(s.armed && s.bridge){
                if(now-last>500)throw std::runtime_error("USB engine stopped");
            }else if(s.armed){
                // A new leader can take over the same shared mapping.
                // Allow a bounded reconnect even if no WDM client is present.
                if(now-last>=180 && now>=retry && s.watch && !s.watch->available()){
                    s.watch->changed();
                    continue;
                }
                if(now-last>3200)throw std::runtime_error("USB engine stopped");
                if(now-last>=180 && now>=retry){
                    if(!o.busy(o.leader) && !o.busy(o.exclusive))spawn();
                    retry=now+800;
                }
            }else{
                if(now-start>3200)throw std::runtime_error("USB engine unavailable");
                if(now>=retry){
                    if(!o.busy(o.leader))spawn();
                    retry=now+800;
                }
            }
            if(WaitForMultipleObjects(s.watch?3u:2u,wait,FALSE,15)==WAIT_OBJECT_0)break;
            continue;
        }
        if(in.token!=token || (s.watch && s.watch->invalid()))continue;
        last=life0404::awakeMillis();
        if(!s.armed){
            first=in; base=in.seq; s.stats.rateRead=48000;
            InterlockedExchange(&s.armed,1);SetEvent(s.ready);
        }else if(rejoining){
            first=in;base=in.seq;rejoining=false;
        }else if(in.run!=first.run){
            if(s.bridge)throw std::runtime_error("Discontinuous engine clock");
            // A callback started before the restart may have completed
            // *after* the new hub discarded old output. A fresh lease makes
            // the hub forget even that queued future block and its sequence.
            s.stats.missing+=uint64_t(pending)*block;
            ++s.shared.handoffs;
            s.health.event(health::restart,pending*block); // elapsed time of a new clock is unknown
            pending=0;rejoining=true;
            lease.token=token=o.bus->next();
            p.in.discard();
            InterlockedExchange(&p.requested,token);
            resync();
            continue;
        }else if(in.seq!=base+pending){
            if(s.bridge)throw std::runtime_error("Discontinuous engine clock");
            // Keep physical capture and backing in a single clock domain.
            const uint64_t skip=uint64_t(unsigned(in.seq-base))*block;
            s.stats.missing+=skip;
            s.skipFrames+=skip;
            s.health.event(health::gap,unsigned(skip));
            pending=0;base=in.seq;
            resync();
        }
        s.stats.intervals=s.stats.valid=in.packets-first.packets;
        s.stats.feedback=in.feedback-first.feedback;
        s.stats.received+=block;
        s.lost.packets=in.lost-first.lost;
        s.shared.starve=in.late-first.late;
        s.shared.clipped=in.clips-first.clips;
        s.shared.drop=in.drop-first.drop;
        ++s.shared.received;
        s.multi.run=in.run;
        s.multi.peers=(std::max)(s.multi.peers,in.peers);
        s.multi.last=in.seq;
        s.multi.first=first.seq;
        memcpy(inputs+pending*block*4,in.pcm,sizeof in.pcm);
        if(++pending<periods)continue;
        if(WaitForSingleObject(s.stop,0)==WAIT_OBJECT_0)break;
        s.health.beat();
        s.blockIO(s.driver,inputs,outputs);
        if(WaitForSingleObject(s.stop,0)==WAIT_OBJECT_0)break;
        if(s.watch && s.watch->invalid())continue;
        if(!s.bridge && unsigned(read(p.in.w))-unsigned(read(p.in.r))>=capacity){
            // Host was blocked inside its callback. These samples have
            // already missed their playback time. Resume on fresh input.
            p.in.discard();
            last=life0404::awakeMillis();
            base+=periods;pending=0;
            continue;
        }
        if(!s.bridge && unsigned(read(p.out.w))-unsigned(read(p.out.r))>capacity-periods){
            s.health.event(health::playback);
            // Do not enqueue half a host period, or move the hub's cursor.
            resync();
            base+=periods;pending=0;
            continue;
        }
        for(unsigned j=0;j<periods;j++){
            Output out{};
            out.token=token;out.seq=base+2*periods+j;
            memcpy(out.pcm,outputs+j*block*2,sizeof out.pcm);
            if(!p.out.put(out))throw std::runtime_error("ASIO playback queue full");
            ++s.shared.sent;s.stats.sent+=block;
        }
        base+=periods;pending=0;
    }
    SecureZeroMemory(inputs,sizeof inputs);SecureZeroMemory(outputs,sizeof outputs);
}
#endif
} // namespace multi0404
