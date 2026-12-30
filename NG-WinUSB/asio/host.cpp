// SPDX-License-Identifier: GPL-3.0-or-later
// Private smoke host. No registration and no audio playback except zeros.
#include "emusbk_iasio.h"
#include "contract.h"
#include "install_path.h"
#ifdef EMU_PANEL
#include "panel_config.h"
#endif
#include <cstdio>
#include <cstring>
#include <string>
#include <stdexcept>
#include <cmath>
#include <atomic>

using GetClass=HRESULT(WINAPI*)(REFCLSID,REFIID,void**);
using Unload=HRESULT(WINAPI*)();
#ifdef EMU_HOST_DELAY
// Test host only. Block just this callback eight times, with silent output.
static HANDLE pauseTimer=nullptr;
static unsigned injections=0;
#endif
void check(bool condition,const char* msg) { if(!condition) throw std::runtime_error(msg); }
template<class T> uint64_t value(T t){return (uint64_t(t.hi)<<32)|t.lo;}
struct Monitor {
    IASIO* driver=nullptr;
    ASIOBufferInfo channels[4]{};
    unsigned n=0, rate=0, block=0, faults=0;
    uint64_t count=0,last=0,peak[2]{},nonzero[2]{},clipped[2]{},maxGap=0;
    bool timing=false, floatInput=false;
    void process(long index,ASIOBool direct,ASIOTime* t) {
        if(index<0 || index>1){++faults;return;}
        if(index!=long(count%2) || !direct || timing!=(t!=nullptr)) ++faults;
        ASIOSamples p{};
        ASIOTimeStamp time{};
        if(driver->getSamplePosition(&p,&time)!=ASE_OK || value(p)!=count*block) ++faults;
        if(t && ((t->timeInfo.flags&7)!=7 || t->timeInfo.sampleRate!=rate ||
               value(t->timeInfo.samplePosition)!=value(p) || value(t->timeInfo.systemTime)>value(time))) ++faults;
        uint64_t stamp=t?value(t->timeInfo.systemTime):value(time);
        if(!stamp || stamp<=last) ++faults;
        if(last && stamp-last>maxGap) maxGap=stamp-last;
        last=stamp;
        for(unsigned c=0;c<n;++c) {
            const auto& b=channels[c];
            auto ptr=static_cast<int32_t*>(b.buffers[index]);
            if(!ptr){++faults;continue;}
            if(b.isInput) {
                for(unsigned j=0;j<block;++j) {
                    uint64_t magnitude=0;
                    if(floatInput){
                        float x=0;
                        memcpy(&x,ptr+j,sizeof x);
                        if(!std::isfinite(x) || std::abs(x)>128.f){++faults;continue;}
                        magnitude=uint64_t(std::abs(double(x))*8388608.);
                    }else{
                        const int64_t x=ptr[j];
                        if(x&255) ++faults;
                        magnitude=uint64_t(x<0?-x:x)>>8;
                    }
                    auto ch=b.channelNum;
                    if(magnitude>peak[ch]) peak[ch]=magnitude;
                    nonzero[ch]+=(magnitude!=0);
                    clipped[ch]+=(magnitude>=8388607);
                }
            } else {
                memset(ptr,0,block*sizeof(int32_t));
            }
        }
#ifdef EMU_HOST_DELAY
        if(injections<4 && count%375==187){
            LARGE_INTEGER due{};
            due.QuadPart=injections%2 ? -120000 : -80000;
            if(!SetWaitableTimer(pauseTimer,&due,0,nullptr,nullptr,FALSE) ||
               WaitForSingleObject(pauseTimer,100)!=WAIT_OBJECT_0) ++faults;
            ++injections;
        }
#endif
        ++count;
    }
};
static Monitor* current=nullptr;
static std::atomic<uint64_t> progress{0};
static void onBuffer(long i,ASIOBool d,ASIOTime* t){
    current->process(i,d,t);
    progress.store(current->count,std::memory_order_relaxed);
}
static void legacy(long i,ASIOBool d){onBuffer(i,d,nullptr);}
static ASIOTime* timed(ASIOTime* t,long i,ASIOBool d){onBuffer(i,d,t);return t;}
static long message(long s,long v,void*,double*) {
    return current->timing && ((s==kAsioSelectorSupported && v==kAsioSupportsTimeInfo) || s==kAsioSupportsTimeInfo);
}
static void changed(ASIOSampleRate){++current->faults;}

struct Library {
    HMODULE handle=nullptr;
    Unload unload=nullptr;
    IASIO* asio=nullptr;
#ifdef ASIO_USE_COM
    bool initialized=false;
    void open() {
        check(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)),"STA");
        initialized=true;
#ifdef ASIO_LOCAL_MANIFEST
        const GUID id=usbAsioId;
        puts("PRIVATE MANIFEST ONLY. Does not test Windows ASIO registration.");
#else
        wchar_t value[128]{};
        DWORD bytes=sizeof value;
        check(RegGetValueW(HKEY_LOCAL_MACHINE,studioDriver?L"SOFTWARE\\ASIO\\E-MU 0404 Studio":L"SOFTWARE\\ASIO\\E-MU 0404 NG WinUSB",L"CLSID",
            RRF_RT_REG_SZ|(sizeof(void*)==8 ? RRF_SUBKEY_WOW6464KEY : RRF_SUBKEY_WOW6432KEY),
            nullptr,value,&bytes)==ERROR_SUCCESS,"ASIO descriptor");
        GUID id{};
        check(CLSIDFromString(value,&id)==S_OK && id==usbAsioId,"ASIO CLSID");
#endif
        auto hr=CoCreateInstance(id,nullptr,CLSCTX_INPROC_SERVER,id,(void**)&asio);
        printf("CoCreateInstance HRESULT=%08lX\n",static_cast<unsigned long>(hr));
        check(SUCCEEDED(hr) && asio,"ASIO COM activation");
        auto loaded=GetModuleHandleW(studioDriver?L"emu0404_studio.dll":L"emu0404_winusb_asio.dll");
        wchar_t location[MAX_PATH]{};
#ifdef ASIO_LOCAL_MANIFEST
        wchar_t exe[MAX_PATH]{};
        check(GetModuleFileNameW(nullptr,exe,MAX_PATH)!=0,"host path");
        std::wstring local(exe);
        local.resize(local.find_last_of(L'\\')+1);
        local+=L"emu0404_winusb_asio.dll";
        check(loaded && GetModuleFileNameW(loaded,location,MAX_PATH) &&
            !_wcsicmp(location,local.c_str()),"private manifest path");
#else
        wchar_t expected[MAX_PATH]{};
        check(location0404::registered(expected,studioDriver,sizeof(void*)==8) &&
            loaded && GetModuleFileNameW(loaded,location,MAX_PATH) &&
            !_wcsicmp(location,expected),"InprocServer32 path");
#endif
        char driver[32]{};
        asio->getDriverName(driver);
        printf("ASIO COM path=%ls driver='%s' v%ld\n",location,driver,asio->getDriverVersion());
    }
    void close() {
        auto refs=asio->Release();
        asio=nullptr;
        check(!refs,"COM lifetime");
        CoFreeUnusedLibrariesEx(0,0);
        CoUninitialize();
        initialized=false;
        puts("COM RELEASE ok");
    }
    ~Library(){
        if(asio){asio->stop();asio->disposeBuffers();asio->Release();}
        if(initialized) CoUninitialize();
    }
#else
    void open() {
        wchar_t exe[4096]{};
        auto n=GetModuleFileNameW(nullptr,exe,_countof(exe));
        check(n && n<_countof(exe),"EXE path");
        std::wstring path(exe);
        path.resize(path.find_last_of(L'\\')+1);
        path+=digitalDriver?L"emu0404_digital.dll":studioDriver?L"emu0404_studio.dll":L"emu0404_winusb_asio.dll";
        handle=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32|LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR);
        check(handle!=nullptr,"LoadLibraryExW");
        GetClass get=nullptr;
        auto raw=GetProcAddress(handle,"DllGetClassObject");
        memcpy(&get,&raw,sizeof get);
        raw=GetProcAddress(handle,"DllCanUnloadNow");
        memcpy(&unload,&raw,sizeof unload);
        check(get && unload && unload()==S_OK && !GetProcAddress(handle,"DllRegisterServer"),"DLL exports");
        IClassFactory* f=nullptr;
        check(get(GUID_NULL,IID_IClassFactory,(void**)&f)==CLASS_E_CLASSNOTAVAILABLE && !f,"unrelated CLSID");
        check(get(usbAsioId,IID_IClassFactory,(void**)&f)==S_OK && f,"class factory");
        auto hr=f->CreateInstance(nullptr,usbAsioId,(void**)&asio);
        f->Release();
        check(hr==S_OK && asio && unload()==S_FALSE,"IASIO creation");
        char driver[32]{};
        asio->getDriverName(driver);
        printf("ASIO driver='%s' v%ld\n",driver,asio->getDriverVersion());
    }
    void close() {
        auto refs=asio->Release();
        asio=nullptr;
        check(!refs && unload()==S_OK,"objects still active");
        check(FreeLibrary(handle)!=FALSE,"FreeLibrary");
        handle=nullptr;
        puts("UNLOADED ok");
    }
    ~Library(){
        if(asio){asio->stop();asio->disposeBuffers();asio->Release();}
        if(handle && unload && unload()==S_OK) FreeLibrary(handle);
    }
#endif
};
void reportError(IASIO* driver,const char* op,ASIOError code) {
    if(code==ASE_OK) return;
    char why[124]{};
    driver->getErrorMessage(why);
    fprintf(stderr,"%s code=%ld error='%s'\n",op,code,why);
    throw std::runtime_error(op);
}
void api(IASIO* d) {
    check(d->getDriverVersion()==EMU_DRIVER_MAJOR,"driver/package version");
    long ni=0,no=0,lo=0,hi=0,pref=0,gran=0;
    check(d->getChannels(&ni,&no)==ASE_OK && ni==(digitalDriver || (!studioDriver && d->getDriverVersion()>=4)?4:2) && no==(digitalDriver?4:2),"getChannels");
    check(d->getBufferSize(&lo,&hi,&pref,&gran)==ASE_OK && lo==128 && hi==1024 &&
          (pref==128 || pref==256 || pref==512 || pref==1024) && gran==-1,"buffers");
    check(d->canSampleRate(384000)==ASE_NoClock && d->setSampleRate(32000)==ASE_NoClock &&
          d->canSampleRate(48000.5)==ASE_NoClock && d->start()!=ASE_OK,"invalid requests");
    for(double hz:{44100.,48000.,88200.,96000.,176400.,192000.}){
#ifdef EMU_PANEL
        const bool ok=digitalDriver?hz<=96000:(studioDriver || hz==48000);
#else
        const bool ok=hz<=96000;
#endif
        check(d->canSampleRate(hz)==(ok?ASE_OK:ASE_NoClock),"rate");
    }
    ASIOClockSource src{};
    long num=1;
    check(d->getClockSources(&src,&num)==ASE_OK && src.isCurrentSource && !src.index &&
          num==1 && d->setClockSource(1)==ASE_NoClock,"clocks");
    printf("ASIO %ld in %ld out block=%ld..%ld preferred=%ld clock=%s\n",ni,no,lo,hi,pref,src.name);
    for(long i=0;i<ni+no;++i) {
        ASIOChannelInfo info{};
        info.isInput=i<ni;
        info.channel=i<ni?i:i-ni;
        auto expected=ASIOSTInt32LSB;
#ifdef EMU_PANEL
        if(info.isInput && routing::load().enabled)expected=ASIOSTFloat32LSB;
#endif
        check(d->getChannelInfo(&info)==ASE_OK && info.type==expected,"type");
        printf("channel%ld='%s' type=%ld\n",i,info.name,info.type);
    }
}
void run(IASIO* d,const wchar_t* spec,bool bridge=false) {
    // Lifetime extends through driver teardown even on a failed worker join.
    static Monitor m;
    m=Monitor{};
    current=&m;
    unsigned seconds=0,mode=0,timing=0;
    wchar_t extra=0;
    check(swscanf_s(spec,L"%u/%u/%u/%u/%u%c",&m.rate,&m.block,&seconds,&mode,&timing,&extra,1u)==5 &&
          mode>=1 && mode<=3 && timing<=1 && seconds>=1 && seconds<=14400,"rate/block/seconds/1=in,2=out,3=duplex/0=legacy,1=time");
    m.driver=d;
    m.timing=timing!=0;
    ASIOCallbacks cb{legacy,changed,message,timed};
    reportError(d,"setSampleRate",d->setSampleRate(m.rate));
    if(bridge)check(d->future(bridgeSelector,nullptr)==ASE_SUCCESS,"WDM role");
    ASIOChannelInfo inType{};inType.isInput=ASIOTrue;
    check(d->getChannelInfo(&inType)==ASE_OK,"input format");
    m.floatInput=inType.type==ASIOSTFloat32LSB;
    ASIOSampleRate hz=0;
    check(d->getSampleRate(&hz)==ASE_OK && hz==m.rate,"getSampleRate");
    ASIOBufferInfo dup[2]{};
    check(d->createBuffers(dup,2,256,&cb)==ASE_InvalidParameter,"duplicate channel");
    for(unsigned i=0;i<4;++i) {
        if(!(mode&(i<2?1u:2u))) continue;
        auto& b=m.channels[m.n++];
        b.channelNum=i%2;
        b.isInput=i<2;
    }
    reportError(d,"createBuffers",d->createBuffers(m.channels,m.n,m.block,&cb));
    long lin=0,lout=0;
    check(d->getLatencies(&lin,&lout)==ASE_OK && lin>0 && lout>0,"latencies");
    printf("RUN hz=%u block=%u seconds=%u mode=%u timeinfo=%u reported_latency=%ld/%ld\n",
        m.rate,m.block,seconds,mode,timing,lin,lout);
    fflush(stdout);
    progress.store(0);
    reportError(d,"start",d->start());
    const auto t0=GetTickCount64();
    const auto secondStart=d->start();
    const auto busyRate=d->setSampleRate(m.rate==48000?44100:48000);
    uint64_t prev=0;
    bool stalled=false;
    const auto deadline=t0+seconds*1000ull;
    auto nextLog=t0+30000;
    for(;;) {
        auto now=GetTickCount64();
        if(now>=deadline) break;
        const auto remaining=deadline-now;
        Sleep(remaining>2000?2000:DWORD(remaining));
        now=GetTickCount64();
        auto count=progress.load(std::memory_order_relaxed);
        if(remaining>=2000 && count==prev) {stalled=true;break;}
        prev=count;
        if(now>=nextLog){
            printf("PROGRESS elapsed_ms=%llu switches=%llu\n",now-t0,count);
            nextLog+=30000;
        }
    }
    const auto elapsed=GetTickCount64()-t0;
    const auto result=d->stop();
    char errText[128]{};d->getErrorMessage(errText);
    if(errText[0])printf("STREAM error=%s\n",errText);
    RunStats s;
    check(d->future(statsSelector,&s)==ASE_SUCCESS,"read stats");
    ShareStats share;
    if(d->future(shareStatsSelector,&share)==ASE_SUCCESS)
        printf("SHARE sent=%llu received=%llu drop=%llu starve=%llu clipped=%llu handoffs=%llu\n",
            share.sent,share.received,share.drop,share.starve,share.clipped,share.handoffs);
    unsigned zero=0;
    if(d->future(zeroFeedbackSelector,&zero)==ASE_SUCCESS)
        printf("EVENTS zero_feedback=%u\n",zero);
    PacketLoss lost{};
    if(d->future(packetLossSelector,&lost)==ASE_SUCCESS)
        printf("LOSS packets=%u replaced_frames=%u\n",lost.packets,lost.frames);
    printf("USB elapsed_ms=%llu clock=%u intervals=%llu valid=%llu rx=%llu tx=%llu feedback=%llu gap=%u startup_err=%llu stale=%llu startup_odd=%llu restored=%u\n",
        elapsed,s.rateRead,s.intervals,s.valid,s.received,s.sent,s.feedback,s.feedbackGap,s.startupErrors,s.stale,s.abnormalStart,s.restored);
    printf("HOST switches=%llu frames=%llu max_gap_us=%.1f faults=%u missing=%llu overruns=%llu nonzero_out_bytes=%llu peak24=%llu/%llu nonzero_in=%llu/%llu clip=%llu/%llu\n",
        m.count,m.count*m.block,m.maxGap*.001,m.faults,s.missing,s.overruns,s.nonzeroOut,m.peak[0],m.peak[1],m.nonzero[0],m.nonzero[1],m.clipped[0],m.clipped[1]);
    reportError(d,"stop",result);
    check(!stalled,"callback stalled");
    if(m.rate!=s.restored && !(d->getDriverVersion()>=4 && m.rate==48000)) {
        printf("RETURN valid=%llu startup_odd=%llu startup_err=%llu stale=%llu feedback=%llu\n",
            s.returnValid,s.returnOdd,s.returnErrors,s.returnStale,s.returnFeedback);
        check(s.returnValid>=16 && s.returnFeedback>=2,"return verification");
    }
    check(d->disposeBuffers()==ASE_OK && d->stop()==ASE_OK && d->disposeBuffers()==ASE_OK,"cleanup");
    check(secondStart==ASE_InvalidMode && busyRate==ASE_InvalidMode,"busy state");
    MultiStats multi;
    if(d->future(multiSelector,&multi)==ASE_SUCCESS && m.rate==48000){
        printf("ENGINE run=%u first=%u last=%u max_clients=%u\n",multi.run,multi.first,multi.last,multi.peers);
        check(multi.run && !m.faults && !s.missing && !s.overruns && !lost.packets &&
              m.count==s.switches && !share.drop && !share.starve && !share.clipped &&
              m.count && std::abs(double(m.count*m.block)/48-elapsed)<65,"multiclient audio or timing");
        puts("PASS MULTI");
        return;
    }
    if(bridge){
        check(!m.faults && !s.missing && !s.overruns && !s.nonzeroOut && !lost.packets &&
              m.count==s.switches && m.nonzero[0] && m.nonzero[1] && share.received>128 &&
              !share.drop && !share.starve && !share.clipped && share.sent==share.received &&
              m.count*128>elapsed*34,"simultaneous input/output or handoff failed");
        puts("PASS WDM role");
        return;
    }
    check(s.rateRead==m.rate && s.restored==48000 && s.valid+settle==s.intervals && s.feedback>=s.intervals/64 &&
          s.feedbackGap<=96 && std::abs(double(s.valid)-elapsed)<75,"clock/throughput/restore");
    double frames=double(s.valid)*m.rate/1000.;
    const double tolerance=4.+s.valid*.02;
    check(std::abs(double(s.received)+lost.frames-frames)<tolerance && std::abs(double(s.sent)+lost.frames-frames)<tolerance,"USB sample count");
#ifndef EMU_HOST_DELAY
    check(!lost.packets && !lost.frames && !zero,"late USB transfer");
#endif
    check(!m.faults && !s.missing && !s.overruns && !s.nonzeroOut && s.switches==m.count &&
          m.count && std::abs(double(m.count*m.block)-frames)<m.block+2*m.rate*.01+tolerance,"ASIO data or timing");
    if((mode&1) && (!m.nonzero[0] || !m.nonzero[1])) puts("NOTE zero input channel");
    puts("PASS");
}
int wmain(int argc,wchar_t** argv) {
    setvbuf(stdout,nullptr,_IONBF,0);
    Library lib;
    try {
        bool bridge=argc==3 && !wcscmp(argv[1],L"--bridge") && !wcscmp(argv[2],L"48000/128/5/3/1");
        bool hardware=bridge || (argc>2 && !wcscmp(argv[1],L"--hardware"));
#ifdef EMU_HOST_DELAY
        check(hardware && argc==3 && !wcscmp(argv[2],L"48000/128/4/3/1"),"fixed delay test only");
        pauseTimer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        check(pauseTimer!=nullptr,"timer");
#endif
        check(hardware || (argc==2 && !wcscmp(argv[1],L"--offline")),"--offline or --hardware rate/block/seconds/mode/time ...");
        if constexpr(digitalDriver)check(!hardware,"Digital host is offline-only");
        lib.open();
        api(lib.asio);
        if(hardware) {
            if(!lib.asio->init(nullptr)) reportError(lib.asio,"init",ASE_NotPresent);
            for(int i=2;i<argc;++i) run(lib.asio,argv[i],bridge);
        }
        lib.close();
#ifdef EMU_HOST_DELAY
        CloseHandle(pauseTimer);
        printf("DELAY n=%u alternating_us=8000/12000\n",injections);
        check(injections==4,"injection count");
#endif
        return 0;
    } catch(const std::exception& e) {fprintf(stderr,"FAIL %s\n",e.what());return 2;}
}
