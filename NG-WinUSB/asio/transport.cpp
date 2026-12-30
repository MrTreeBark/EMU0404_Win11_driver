// SPDX-License-Identifier: GPL-3.0-or-later
#include "stream_setup.h"
#include "midi_usb.h"
#include "session.h"
#include "lifecycle.h"
#ifdef EMU_PANEL
#include "panel_usb.h"
#endif
#ifdef EMU_SHARE
#include "share.h"
#endif

namespace {
#ifdef ASIO_CLOCK_TRACE
// Test configuration only. No file I/O, allocation or logging inside the pump.
struct ClockTrace {
    struct Point {
        unsigned up=0, down=0, other=0;
        int64_t minLead=0, maxLead=0, lastLead=0, rxDeviation=0, txDeviation=0;
    };
    Point seconds[19]{};
    unsigned last=0;
    void observe(const RunStats& s, const Slot& f) {
        if(s.hz!=48000 || !s.valid || s.valid>190000) return;
        last=unsigned((s.valid-1)/10000);
        auto& p=seconds[last];
        if(f.packet.Length==4) {
            ULONG raw=0;
            memcpy(&raw,f.data,4);
            if(raw==0x301000) ++p.up;
            else if(raw==0x2ff000) ++p.down;
            else if(raw!=0x300000) ++p.other;
        }
        p.rxDeviation=int64_t(s.received)-int64_t(48*s.valid);
        p.txDeviation=int64_t(s.sent)-int64_t(48*s.valid);
        p.lastLead=p.txDeviation-p.rxDeviation;
        if(s.valid%10000==1 || p.lastLead<p.minLead) p.minLead=p.lastLead;
        if(s.valid%10000==1 || p.lastLead>p.maxLead) p.maxLead=p.lastLead;
    }
    void report() const {
        for(unsigned j=0;j<=last;++j) {
            auto& p=seconds[j];
            printf("TRACE block=%u plus=%u minus=%u other=%u cumulative_rx_delta=%lld cumulative_tx_delta=%lld lead=%lld..%lld end=%lld\n",
                j,p.up,p.down,p.other,p.rxDeviation,p.txDeviation,p.minLead,p.maxLead,p.lastLead);
        }
    }
};
#endif
std::wstring path0404() {
    GUID g{};
    need(SUCCEEDED(CLSIDFromString(projectId,&g)), "Invalid interface GUID");
    return locate(g);
}

void pump(Device& d, EmusbkEngine& session, UCHAR previous, bool returning=false
#ifdef EMU_SHARE
          , share0404::Link* link=nullptr
#endif
          ) {
    auto& s=session.stats;
#ifdef EMU_SHARE
    auto* tap=link && !session.bridge && s.hz==48000 ? link : nullptr;
#endif
    if(session.watch)session.watch->check();
    const auto alt=selectedAlt(d);
    const unsigned perMs=d.packets();
    selectPath(d,true);
    setRate(d);
    // At 4x rates the clock selector can echo before the analog path locks.
    // Re-open the capture alt at the new rate before opening playback.
    // Never send a rate write to a playing endpoint.
    if(perMs==2 && previous!=d.target){
        parkBoth(d);
        Sleep(80);
        selectPath(d,true);
        d.check_clocks(true);
    }
    need(clock_start(alt)!=0,"NG packet clock");
    selectPath(d,false);
    d.check_clocks(true);
    s.rateRead=hz[d.target];
#ifdef EMU_PANEL
    desk::Live meter(d,s.rateRead,!returning);
#endif
    std::array<Slot,depth> rx,tx,feedback;
    for(unsigned n=0;n<depth;++n) {
        rx[n].init(d,false,true);
        tx[n].init(d,false);
        feedback[n].init(d,true);
    }
#ifdef ASIO_CLOCK_TRACE
    ClockTrace trace;
#endif
    // Prefill capture on the 44.1 kHz quad-rate clock. No output or
    // callbacks during the lead-in, no extra delay after ASIO starts.
    std::array<Slot,8> lead;
    const bool warm=d.target==4;
    if(warm)for(auto& part:lead)part.init(d,false,true);
    AudioTask task(true);
    ULONG base=0;
    LARGE_INTEGER stamp{};
    win(WinUsb_GetCurrentFrameNumber(d.base,&base,&stamp),"bus frame");
    win(WinUsb_GetAdjustedFrameNumber(&base,stamp),"adjusted frame");
    base+=12;
    if(warm)for(auto& part:lead)part.submit(false,true,base++);
    std::array<bool,depth> expired{};
    auto submit=[&](uint64_t i, bool running) {
        const auto n=static_cast<size_t>(i%depth);
        if(session.watch)session.watch->check();
        const ULONG next=base+static_cast<ULONG>(i);
        // The ASIO host can block in play(). Prepare it BEFORE handing
        // any of the three buffers to the controller. Never submit stale
        // USB frames or let the three pipes drift apart after a stall.
        tx[n].prepare(running?session.play:nullptr,session.driver);
#ifdef EMU_SHARE
        if(running && tap)tap->playback(tx[n].data,tx[n].length);
#endif
        rx[n].prepare();
        feedback[n].prepare();
        expired[n]=false;
        if(running) {
            ULONG now=0;
            win(WinUsb_GetCurrentFrameNumber(d.base,&now,&stamp),"bus clock");
            win(WinUsb_GetAdjustedFrameNumber(&now,stamp),"bus adjustment");
            if(static_cast<LONG>(next-now)<2) {
                expired[n]=true;
                return;
            }
        }
        rx[n].dispatch(i!=0,true,next);
        tx[n].dispatch(i!=0,true,next);
        feedback[n].dispatch(i!=0,true,next);
        // Inspect the prepared bytes, never persist samples. Every slot remains
        // owned by WinUSB until completion, so this check runs in the reap path.
    };
    for(unsigned i=0;i<depth;++i) submit(i,false);
    if(warm)for(auto& part:lead)part.finish(true);

    unsigned gap=0, outstanding=depth, consecutiveLost=0;
    bool stopping=false;
    for(uint64_t i=0;outstanding;++i) {
        const auto n=static_cast<size_t>(i%depth);
        Slot& in=rx[n];
        auto& f=feedback[n];
        if(!expired[n]){
            in.finish(i<2 && hz[previous]>s.hz);
            if(in.completionError) ++s.startupErrors;
            tx[n].finish();
            f.finish(false,true);
        }
        if(session.watch)session.watch->check();
        --outstanding;
        ++s.intervals;
        bool accepted=false;
        if(f.packet.Length==4) {
            ULONG raw=0;
            memcpy(&raw,f.data,4);
            const double rate=raw/65536.0;
            // A late feedback read can complete with four zero bytes even
            // between regular reports. Do not feed 0 Hz into the clock or
            // reset the gap watchdog. Capture validation below still applies.
            if(!raw && i>=settle && s.feedback && !returning) {
                ++session.zeroFeedback;
            } else if(std::abs(rate-s.hz*.001/perMs)<=.25) {
                need(clock_feedback(f.data)!=0,"NG rejected feedback");
                ++s.feedback;
                gap=0;
                accepted=true;
            } else {
                if(!(i<settle && !s.feedback && s.stale<2 && previous!=d.target &&
                     std::abs(rate-hz[previous]*.001/(previous>=4?2:1))<=.25)){
                    char why[96]{};
                    snprintf(why,sizeof why,"FB %08lX, USB %lu gap %u IN %lu/%lu",raw,f.desired,gap,
                             in.packet.Length,d.capacity());
                    throw std::runtime_error(why);
                }
                ++s.stale;
            }
        }
        if(!accepted) {
            if(++gap>s.feedbackGap) s.feedbackGap=gap;
            need(gap<=((i>=96 && s.feedback)?64u:96u),"Missing clock feedback");
        }
        unsigned bytes=in.packet.Length;
        const bool ok=bytes>=perMs*(d.capacity()-4-2*d.stride()) && bytes<=perMs*(d.capacity()-4) && bytes%d.stride()==0;
        for(unsigned j=0;j<tx[n].length;++j) s.nonzeroOut+=(tx[n].data[j]!=0);
        if(i<settle) {
            if(!ok) ++s.abnormalStart;
        } else {
            if(expired[n]){
                need(++consecutiveLost<=8,"USB scheduling stall over 8 ms beyond reserve");
                bytes=tx[n].length;
                memset(in.data,0,bytes);
                ++session.lost.packets;
                session.health.event(health::usbLoss);
                session.lost.frames+=bytes/d.stride();
                if(consecutiveLost==1 && session.notifyHost) session.notifyHost(15,0,nullptr,nullptr);
            } else {
                if(!ok){
                    char why[95]{};
                    snprintf(why,sizeof why,"Invalid RX bytes %u len2 %lu off2 %lu state %lx",bytes,
                        in.parts[1].Length,in.parts[1].Offset,ULONG(in.parts[1].Status));
                    throw std::runtime_error(why);
                }
                consecutiveLost=0;
                s.received+=bytes/d.stride();
                s.sent+=tx[n].length/d.stride();
            }
            ++s.valid;
            if(!(s.valid%64))session.health.beat();
#ifdef EMU_PANEL
            meter.measure(in.data,bytes,tx[n].data,tx[n].length,session.lost.packets,
                          (std::max)(1u,session.multi.peers));
#endif
#ifdef ASIO_CLOCK_TRACE
            trace.observe(s,f);
#endif
        }
        // On a rate change, the control register can report the new rate
        // while the first two capture packets still have the old size.
        // Verify a fresh duplex stream before releasing the device. Never
        // run host callbacks or send host samples during this phase.
        if(returning) stopping=s.valid>=16 && s.feedback>=2;
        else stopping=stopping || WaitForSingleObject(session.stop,0)==WAIT_OBJECT_0;
#ifdef EMU_SHARE
        if(!stopping && link && session.bridge && link->requested())stopping=true;
#endif
        if(!stopping) {
            if(!returning && !session.armed && i>=settle && s.feedback) {
                InterlockedExchange(&session.armed,1);
                SetEvent(session.ready);
            }
            if(session.armed && session.record)
                stopping=session.record(session.driver,in.data,bytes,bytes/d.stride())!=0;
#ifdef EMU_SHARE
            if(session.armed && tap && !stopping)tap->capture(in.data,bytes);
#endif
            if(!stopping) {
                submit(i+depth,session.armed!=0);
                ++outstanding;
            }
        }
        // submit() cleared the IN data *before* handing the slot back to USB.
        // On stop Slot's destructor wipes all remaining capture memory.
    }
#ifdef ASIO_CLOCK_TRACE
    if(s.hz==48000 && !returning) trace.report();
#endif
}
}

bool EmusbkEngine::present(char* message) {
    try {
        (void)path0404();
        return true;
    } catch(const std::exception& e) {
        snprintf(message,124,"MI_00: %.112s",e.what());
        return false;
    }
}

#if defined(EMU_PANEL) && !defined(EMU_HUB) && defined(_WIN64)
// Peak-only view. 0 poll, 1 read, 2/3 limiter, 4/5 digital format,
// 6/7 clock, 8..11 idle sample rate, 12 clear over flags.
// Read the per-session MIDI counters only. No device handle or MIDI start.
extern "C" __declspec(dllexport) int WINAPI EmuMidiState(DWORD* counts,int count){
    if(!counts || count!=3)return -1;
    std::fill(counts,counts+3,0ul);
    try{
        midi0404::Names names;
        midi0404::Channel port(names);
        return port.status(counts);
    }catch(...){return -1;}
}
extern "C" __declspec(dllexport) int WINAPI EmuPanelState(int action,LONG* result,int count){
    if(!result || (count!=26 && count!=31) || action<0 || action>15)return -1;
    std::fill(result,result+count,0L);
    try{
        // Idle panel probe. Enumerate only, never take the streaming handle.
        if(action==15){path0404();return 3;}
        desk::View v;v.open(false);
        desk::Data snapshot{};
        auto copy=[&](desk::Data& s){
            using desk::read;
            result[0]=read(s.hz); result[1]=read(s.limiter); result[2]=read(s.serial);
            for(unsigned i=0;i<4;i++)result[i+3]=read(s.peak[i]);
            result[7]=read(s.loss);result[8]=read(s.clients);
            result[9]=read(s.clock);result[10]=read(s.format);result[11]=read(s.detected);
            result[12]=read(s.locked);result[13]=read(s.src);result[14]=read(s.firmware);
            if(count>=31){
                result[26]=read(s.channels);
                for(unsigned j=0;j<4;j++)result[27+j]=read(s.peak[4+j]);
            }
        };
        if(v.state && desk::read(v.state->hz)){
            auto& s=*v.state;
            InterlockedExchange(&s.watch,LONG(GetTickCount()));
            if(action && action!=12){
                if(action>5)return -4;
                if(InterlockedCompareExchange(&s.request,action,0)!=0)return -2;
                for(int i=0;i<100 && desk::read(s.request) && desk::read(s.hz);i++)Sleep(10);
                if(desk::read(s.request)||!desk::read(s.hz)||desk::read(s.answer)!=1)return -2;
            }
            copy(s);
            routing::Controls ctl;ctl.open(false);
            if(ctl.slots)for(int j=0;j<4;j++){
                auto& slot=ctl.slots[j];
                if(action==12)InterlockedExchange(&slot.clip,0);
                if(!desk::read(slot.pid)||GetTickCount()-DWORD(desk::read(slot.seen))>350 ||
                   desk::read(slot.kind)<=result[24])continue;
                result[24]=desk::read(slot.kind);result[25]=desk::read(slot.pid);
                for(int k=0;k<4;k++){
                    result[k+15]=desk::read(slot.source[k]);
                    result[k+19]=desk::read(slot.bus[k]);
                }
                result[23]=desk::read(slot.clip);
            }
            return 2;
        }
        if(!action||action==12)return 0;
        midi0404::Priority priority;
        Device d;d.verbose=false;d.open(path0404());
        if(action>=8)desk::idleRate(d,UCHAR(action>12?action-9:action-8));
        else if(action>=2&&!desk::change(d,action))return -2;
        auto rate=d.clock(false);
        if(rate>=6)return -3;
        snapshot.hz=LONG(hz[rate]);snapshot.firmware=desk::firmware(d);
        desk::inspect(d,snapshot);copy(snapshot);
        return 1;
    }catch(...){return -1;}
}
extern "C" __declspec(dllexport) int WINAPI EmuHealth(LONG* out,int count){
    if(!out || count!=20)return 0;
    static health::View view;view.open();if(!view.mem)return 0;
    using share0404::read;
    auto& s=*view.mem;
    out[0]=read(s.missing);out[1]=read(s.gaps);out[2]=read(s.resets);out[3]=read(s.late);
    out[4]=read(s.errors);out[5]=read(s.loss);out[6]=read(s.last);out[7]=read(s.tick);
    for(int i=0;i<6;i++){
        LONG time=read(s.seen[i]);
        out[8+i]=time && GetTickCount()-DWORD(time)<1500?read(s.kind[i]):0;
        out[14+i]=read(s.frames[i]);
    }
    return 1;
}
extern "C" __declspec(dllexport) int WINAPI EmuMixNotify(){
    try{
        routing::Controls ctl;ctl.open(false);
        if(!ctl.slots)return 0;
        // The panel is not a DAW. Read the stored preferences for Audacity.
        auto cfg=routing::load(true);
        if(!cfg.enabled)return -1;
        int n=0;
        for(int i=0;i<4;i++){
            auto& slot=ctl.slots[i];
            if(!desk::read(slot.pid))continue;
            const auto v=DWORD(desk::read(slot.sequence))|1u;
            InterlockedExchange(&slot.sequence,LONG(v));
            InterlockedExchange(&slot.config,LONG(cfg.word));
            for(int j=0;j<4;j++)InterlockedExchange(&slot.knob[j],LONG(cfg.gain[j]*16777216));
            InterlockedExchange(&slot.sequence,LONG(v+1));
            ++n;
        }
        return n;
    }catch(...){return -1;}
}
#endif

#ifdef EMU_MULTI
#include "multi.h"
#endif
static void hardware(EmusbkEngine& session
#ifdef EMU_SHARE
                     , share0404::Link& link
#endif
                    ) {
        midi0404::Priority priority;
        Device d;
        d.verbose=false;
        auto endpoint=session.watch?emu0404::path(emu0404::interfaceId,&session.watch->identity):path0404();
        if(session.watch)session.watch->check();
        d.open(endpoint); // exclusive handle also serializes clock.c
        midi0404::Worker midi;
        try{midi.begin(&d);}catch(...){/* MIDI is optional. */}
        idle(d);
#ifdef EMU_PANEL
        d.expectedClock=d.clock(true);
        need(d.expectedClock<2,"Unknown sync source");
#else
        need(d.clock(true)==0,"Use the internal clock");
#endif
        const auto previous=d.clock(false);
        need(previous<6,"Cannot safely restore current sample rate");
        UCHAR target=0;
        while(target<6 && hz[target]!=session.stats.hz) ++target;
        need(target<6,"Unsupported rate");
#ifdef EMU_PANEL
        if(d.expectedClock)need(previous==target && desk::reg(d,14,2)==LONG(hz[target]) &&
            desk::reg(d,14,3)==1,"External sync mismatch or missing digital lock");
        InterlockedExchange(&session.clockSource,d.expectedClock);
#endif
        if(session.idleRate<0)session.idleRate=previous;
        const auto idleBefore=static_cast<UCHAR>(session.idleRate);
        auto restore=[&](bool verify) {
            parkBoth(d);
#ifdef EMU_PANEL
            if(d.expectedClock){d.check_clocks(true);session.stats.restored=hz[target];return;}
#endif
            need(d.clock(true)==0,"External clock changed");
            d.digital=false;
            d.target=idleBefore;
            const auto actual=d.clock(false);
            need(actual<6,"Unknown rate after stop");
            if(verify && actual!=idleBefore) {
                EmusbkEngine flush;
                auto& f=flush.stats;
                f.hz=hz[idleBefore];
                pump(d,flush,actual,true);
                session.stats.returnValid=f.valid;
                session.stats.returnOdd=f.abnormalStart;
                session.stats.returnErrors=f.startupErrors;
                session.stats.returnStale=f.stale;
                session.stats.returnFeedback=f.feedback;
                need(!f.nonzeroOut && f.valid>=16 && f.feedback>=2,"Restore stream validation");
                parkBoth(d);
            } else if(actual!=idleBefore) {
                selectPath(d,true);
                setRate(d);
                parkBoth(d);
            }
            d.check_clocks(true);
            session.stats.restored=hz[idleBefore];
        };
        d.digital=digitalDriver;
        d.target=target;
        try {
            pump(d,session,previous,false
#ifdef EMU_SHARE
                ,&link
#endif
                );
        } catch(...) {
            if(!session.watch || !session.watch->invalid()){
                try { restore(false); } catch(...) { session.stats.restored=0; }
            }
            throw;
        }
        if(!session.watch || !session.watch->invalid())restore(true);
}

#ifdef EMU_SHARE
static void follow(EmusbkEngine& e,share0404::Link& link) {
    using namespace share0404;
    AudioTask priority(true);
    auto& mem=*link.mem;
    unsigned char input[bytes]{},output[bytes]{};
    HANDLE waits[]={e.stop,link.tick.value};
    link.id=mem.next();
    InterlockedExchange(&mem.listener,link.id);
    auto last=GetTickCount64();
    LONG generation=0;
    bool failed=false;
    while(WaitForSingleObject(e.stop,0)==WAIT_TIMEOUT && link.requested()){
        LONG current=read(mem.generation);
        if(current && current!=generation) {
            if(read(mem.rate)!=48000){failed=true;break;}
            generation=current;
        }
        if(!current || !mem.input.receive(current,link.id,input)){
            if(GetTickCount64()-last>600){failed=true;break;}
            if(WaitForMultipleObjects(2,waits,FALSE,12)==WAIT_OBJECT_0)break;
            continue;
        }
        last=GetTickCount64();
        if(!e.armed){InterlockedExchange(&e.armed,1);SetEvent(e.ready);}
        e.stats.rateRead=48000;
        ++e.shared.received;
        if(e.record(e.driver,input,bytes,block))break;
        memset(output,0,sizeof output);
        if(e.play(e.driver,output,bytes,block))break;
        if(mem.output.send(current,link.id,output))++e.shared.sent;
        else ++e.shared.drop;
    }
    InterlockedExchange(&mem.listener,0);
    link.id=0;
    SecureZeroMemory(input,sizeof input);SecureZeroMemory(output,sizeof output);
    if(failed && WaitForSingleObject(e.stop,0)!=WAIT_OBJECT_0 && link.requested())
        throw std::runtime_error("Shared audio requires a live 48 kHz ASIO stream");
}

static void route(EmusbkEngine& e){
    share0404::Link link(e.shared);
    if(!e.bridge){
        // Allow a bridge thread in requested() to release its brief probe.
        need(link.primary.acquire(40),"ASIO already in use");
        need(link.usb.acquire(1800),"WDM did not release USB");
        link.publish(e.stats.hz);
        hardware(e,link);
        return;
    }
    need(link.bridge.acquire(),"WDM bridge already running");
    while(WaitForSingleObject(e.stop,0)==WAIT_TIMEOUT){
        e.armed=0;
        if(link.requested()){
            follow(e,link);
        }else if(link.usb.acquire(10)){
            if(!link.requested())hardware(e,link);
            link.usb.release();
        }else continue;
        if(WaitForSingleObject(e.stop,0)==WAIT_TIMEOUT)++e.shared.handoffs;
    }
}
#endif

#ifdef EMU_HUB
#include "hub.inc"
#else
DWORD WINAPI EmusbkEngine::run(void* arg) {
    auto& session=*static_cast<EmusbkEngine*>(arg);
    session.health.open();
    try {
#if defined(EMU_MULTI)
        life0404::Watch watch;
        watch.subscribe();
        session.watch=&watch;
        struct Forget { EmusbkEngine& e;~Forget(){e.watch=nullptr;} } forget{session};
        multi0404::Objects o;
        if(shareable0404(session.stats.hz))multi0404::client(session,o);
        else{
            need(o.exclusive.acquire(25),"Rate in use");
            need(o.usb.acquire(600),"Stop other ASIO clients before changing rate");
            session.health.start(5,digitalDriver?4:3,session.frames);
            health::End closeHealth{session.health};
            life0404::exclusive(session,watch,[&](){hardware(session);});
        }
#elif defined(EMU_SHARE)
        route(session);
#else
        hardware(session);
#endif
        return 0;
    } catch(const std::exception& e) {
        session.health.event(health::classify(e.what()));
        snprintf(session.error,sizeof session.error,"%.96s (interval %llu)",e.what(),session.stats.intervals);
    } catch(...) {
        session.health.event(health::transport);
        strcpy_s(session.error,"Unhandled streaming error");
    }
    return 1;
}
#endif
