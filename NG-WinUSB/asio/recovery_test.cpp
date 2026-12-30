// SPDX-License-Identifier: GPL-3.0-or-later
// Drive the production client from a private bus with deterministic test data.
// No USB handles, ASIO registration, launch of a real hub or sound output.
#include <atomic>
#include <thread>
#include <cstdio>
struct AudioTask {explicit AudioTask(bool){}};
#include "multi.h"
using namespace multi0404;
static std::atomic<unsigned> launched{0},messages{0};
static void mockLaunch(){++launched;}
static long request(long sel,long,void*,double*){if(sel==5)++messages;return 1;}
static void check(bool result,const char* why){
    if(!result){fprintf(stderr,"FAIL %s\n",why);ExitProcess(2);}
}
template<class T> void waitUntil(T predicate,const char* why){
    const auto end=GetTickCount64()+1350;
    while(!predicate()){check(GetTickCount64()<end,why);Sleep(1);}
}
struct Host {
    unsigned periods=0;
    std::atomic<unsigned> calls{0};
    static void callback(void* arg,const int32_t* src,int32_t* dst){
        Host& self=*static_cast<Host*>(arg);
        for(unsigned j=0;j<self.periods*block;++j){
            int32_t expected=src[0]+int32_t(j/block);
            for(unsigned c=0;c<4;++c)
                check(src[j*4+c]==expected,"mixed clock epochs or partial callback");
            dst[2*j]=dst[2*j+1]=expected;
        }
        ++self.calls;
    }
};
static void simulate(unsigned n,bool outage){
    auto suffix=L"test.ardour."+std::to_wstring(GetCurrentProcessId())+L".";
    Objects hub(suffix);
    check(hub.leader.acquire(),"sim leader");
    launched=0;messages=0;
    Host host;host.periods=n;
    Handle stop,ready;
    stop.set(CreateEventW(nullptr,TRUE,FALSE,nullptr));
    ready.set(CreateEventW(nullptr,TRUE,FALSE,nullptr));
    EmusbkEngine e;
    e.ready=ready.value;e.stop=stop.value;e.frames=n*block;
    e.blockIO=Host::callback;e.driver=&host;e.notifyResync=request;
    auto& p=hub.bus->ports[1];
    std::thread worker([&]{
        try{Objects guest(suffix);client(e,guest,mockLaunch);}
        catch(const std::exception& ex){fprintf(stderr,"%s\n",ex.what());ExitProcess(3);}
    });
    waitUntil([&]{return read(p.requested)!=0;},"slot");
    LONG token=read(p.requested);
    auto send=[&](unsigned run,unsigned seq,unsigned count){
        for(unsigned j=0;j<count;++j){
            Input in{};in.seq=seq+j;in.token=token;in.run=run;
            for(auto& row:in.pcm)for(auto& x:row)x=int32_t(run*10000+seq+j);
            check(p.in.put(in),"inject");
        }
        SetEvent(hub.tick[1].value);
    };
    auto expect=[&](unsigned run,unsigned seq){
        for(unsigned j=0;j<n;++j){
            Output o{};
            waitUntil([&]{return p.out.pop(o);},"no return");
            check(o.token==token && o.seq==seq+2*n+j,"incorrect playback deadline");
            check(o.pcm[0][0]==int32_t(run*10000+seq+j),"stale audio");
        }
    };
    send(51,50,n);expect(51,50);
    send(51,50+n,n-1);
    waitUntil([&]{return read(p.in.w)==read(p.in.r);},"partial block");
    if(outage){
        hub.leader.release();
        waitUntil([&]{return launched.load()!=0;},"no respawn request");
        check(hub.leader.acquire(),"new leader");
    }
    send(52,0,1);
    waitUntil([&]{return read(p.requested)!=token;},"no reattach");
    token=read(p.requested);check(token!=0,"aborted");
    p.out.discard();send(52,1,n);expect(52,1);
    send(52,1+n,n-1);
    send(52,3*n+1,n);expect(52,3*n+1);
    Output junk{};
    for(unsigned j=0;j<capacity;++j)check(p.out.put(junk),"fill");
    send(52,4*n+1,n);
    waitUntil([&]{return messages.load()==3;},"playback overflow not reported");
    p.out.discard();
    send(52,5*n+1,n);expect(52,5*n+1);
    SetEvent(e.stop);worker.join();
    check(host.calls==5 && launched==unsigned(outage) && e.shared.handoffs==1 && e.stats.overruns==3,"events");
    check(read(p.requested)==0 && !hub.busy(hub.owner[1]),"lease retained");
    check(e.skipFrames==uint64_t(2*n)*block,"gap was not counted on the ASIO timeline");
    printf("PASS size=%u outage=%d callbacks=%u switches=%llu resync=%u missing=%llu\n",
           n*block,int(outage),host.calls.load(),e.shared.handoffs,messages.load(),e.stats.missing);
}
static std::atomic<bool> online{true};
static std::atomic<int> clears{0};
static void unplug(life0404::Watch& w,bool up){
    online=up;
    w.device(nullptr,&w,up?CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL:CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL,nullptr,0);
}
static void events(){
    using life0404::Watch;
    auto suffix=L"test.lifecycle."+std::to_wstring(GetCurrentProcessId())+L".";
    Objects hub(suffix);
    check(hub.leader.acquire(),"sim leader");
    Host host;host.periods=8;
    Handle stop,ready;
    stop.set(CreateEventW(nullptr,TRUE,FALSE,nullptr));
    ready.set(CreateEventW(nullptr,TRUE,FALSE,nullptr));
    Watch w;w.testPresent=[](){return online.load();};
    EmusbkEngine e;
    e.watch=&w;e.ready=ready.value;e.stop=stop.value;e.frames=8*block;
    e.blockIO=Host::callback;e.driver=&host;e.notifyResync=request;
    e.resetAudio=[](void*){++clears;};
    auto& p=hub.bus->ports[1];
    std::thread worker([&]{
        try{Objects guest(suffix);client(e,guest,mockLaunch);}
        catch(const std::exception& ex){fprintf(stderr,"%s\n",ex.what());ExitProcess(3);}
    });
    LONG previous=0;
    for(unsigned epoch=1;epoch<=3;epoch++){
        waitUntil([&]{return read(p.requested)!=0;},"slot did not resume");
        LONG token=read(p.requested);
        check(token!=previous,"reused stale lease");
        auto send=[&](unsigned seq,LONG key){
            Input in{};in.seq=seq;in.token=key;in.run=epoch;
            for(auto& row:in.pcm)for(auto& x:row)x=int32_t(epoch*10000+seq);
            check(p.in.put(in),"inject");
        };
        if(previous)send(999,previous);
        for(unsigned j=0;j<13;j++)send(j,token);
        SetEvent(hub.tick[1].value);
        for(unsigned j=0;j<8;j++){
            Output o{};
            waitUntil([&]{return p.out.pop(o);},"no return");
            check(o.token==token && o.seq==16+j && o.pcm[0][0]==int(epoch*10000+j),"stale data after reattach");
        }
        waitUntil([&]{return read(p.in.w)==read(p.in.r);},"partial block");
        previous=token;
        if(epoch==2)w.energy(&w,PBT_APMSUSPEND,nullptr);
        else unplug(w,false);
        waitUntil([&]{return !read(p.requested);},"active during disconnect");
        if(epoch==1){
            Sleep(3450);
            check(!read(p.requested) && !launched && host.calls==1,"restarted while absent");
            unplug(w,true);
        }else if(epoch==2){
            unplug(w,true);Sleep(250);
            check(!read(p.requested),"opened during suspend");
            w.energy(&w,PBT_APMRESUMEAUTOMATIC,nullptr);
            w.energy(&w,PBT_APMRESUMESUSPEND,nullptr);
        }
    }
    auto t=GetTickCount64();SetEvent(e.stop);worker.join();
    check(GetTickCount64()-t<450 && host.calls==3 && clears==2 && messages==2 &&
          !hub.busy(hub.owner[1]),"stop/clear/resync");
    printf("PASS shared: long unplug, suspend, duplicate resume, 3 epochs, rejected late packets, stop offline\n");

    ResetEvent(e.stop);e.armed=0;unsigned runs=0;online=true;
    Watch exclusive;exclusive.testPresent=w.testPresent;
    life0404::exclusive(e,exclusive,[&]{
        if(++runs==1){
            e.armed=1;e.stats.feedback=50;e.stats.switches=7;
            exclusive.energy(&exclusive,PBT_APMSUSPEND,nullptr);
            exclusive.energy(&exclusive,PBT_APMRESUMEAUTOMATIC,nullptr);
            exclusive.check();
        }
        check(!e.armed && !e.stats.feedback && e.stats.switches==7 && !exclusive.invalid(),"old clock");
        if(runs==2)throw std::runtime_error("transient busy");
    });
    check(runs==3 && clears==4,"exclusive restart");
    bool failed=false;
    try{life0404::exclusive(e,exclusive,[]{throw std::runtime_error("init error");});}
    catch(...){failed=true;}
    check(failed,"masked startup error");
    printf("PASS exclusive: new feedback, clock continuity, transient busy, initial error preserved\n");
}
int main(int argc,char** argv){
    if(argc==2 && !strcmp(argv[1],"--life")){events();return 0;}
    if(argc==2 && !strcmp(argv[1],"--subscribe")){
        for(unsigned i=0;i<8;i++){life0404::Watch w;w.subscribe();w.check();}
        puts("PASS native PnP and power registration, enumeration, unsubscribe");return 0;
    }
    for(unsigned i:{1u,2u,4u,8u})simulate(i,i==8);return 0;}
