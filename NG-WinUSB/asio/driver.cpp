// SPDX-License-Identifier: GPL-3.0-or-later
#include "emusbk_asio.h"
#include "session.h"
#include <new>
#include <atomic>
#include <cstdio>

static std::atomic<long> objects{0}, locks{0};
constexpr long outputCount=digitalDriver?4:2;
#if defined(EMU_DIGITAL) || (defined(EMU_MULTI) && !defined(EMU_STUDIO))
constexpr long inputCount=4;
#else
constexpr long inputCount=2;
#endif
constexpr int kDefaultBufferFrames=preferredFrames, kDefaultPollUs=1000, kDefaultUrbsInFlight=depth;
#include "physical.inc"

EmuAsioDriver::~EmuAsioDriver() {
    disposeBuffers();
    delete m_eng_out;
    --objects;
}
HRESULT STDMETHODCALLTYPE EmuAsioDriver::QueryInterface(REFIID id,void** pp) {
    if(!pp) return E_POINTER;
    *pp=nullptr;
    if(id!=IID_IUnknown && id!=usbAsioId) return E_NOINTERFACE;
    *pp=static_cast<IASIO*>(this);
    AddRef();
    return S_OK;
}
ASIOBool EmuAsioDriver::init(void*) {
    if(m_initialized) return ASIOTrue;
    if(!EmusbkEngine::present(m_lastError)) return ASIOFalse;
    m_eng_out=new(std::nothrow) EmusbkEngine;
    if(!m_eng_out) return ASIOFalse;
#ifdef EMU_PANEL
    m_eng_out->prefs=routing::load();
    m_sampleRate=studioDriver?m_eng_out->prefs.hz():48000;
    if constexpr(digitalDriver) if(m_sampleRate>96000)m_sampleRate=48000;
    m_preferred_buffer_frames=int(m_eng_out->prefs.buffer());
#endif
    m_initialized=true;
    return ASIOTrue;
}
void EmuAsioDriver::getDriverName(char* name) {
    if(name) strcpy_s(name,32,digitalDriver?"E-MU 0404 Digital":studioDriver?"E-MU 0404 Studio":"E-MU 0404 NG WinUSB");
}
long EmuAsioDriver::getDriverVersion() {
    return EMU_DRIVER_MAJOR;
}
void EmuAsioDriver::getErrorMessage(char* msg) {
    if(msg) strncpy_s(msg,124,m_lastError,_TRUNCATE);
}
ASIOError EmuAsioDriver::getLatencies(long* in,long* out) {
    if(!in || !out) return ASE_InvalidParameter;
    const long b=m_buffer_size ? m_buffer_size : m_preferred_buffer_frames;
    const long ms=(long)m_sampleRate/1000;
    // Software estimate from the actual capture preroll and scheduled USB frames.
    // No claim about converter/group delay without a physical loopback.
    *in=b+long(fifoMs)*ms;
    *out=b+long(depth*m_sampleRate/1000.+.5);
#ifdef EMU_PANEL
    if constexpr(!digitalDriver) if(m_eng_out && !m_eng_out->bridge && m_eng_out->prefs.compensate()){
        const long total=routing::measured(unsigned(m_sampleRate),unsigned(b));
        if(total>*out && total<=long(m_sampleRate/4))*in=total-*out;
    }
#endif
    return ASE_OK;
}
ASIOError EmuAsioDriver::getBufferSize(long* lo,long* hi,long* pref,long* step) {
    if(!lo || !hi || !pref || !step) return ASE_InvalidParameter;
    *lo=128; *hi=1024; *pref=m_preferred_buffer_frames; *step=-1;
    return ASE_OK;
}
ASIOError EmuAsioDriver::canSampleRate(ASIOSampleRate hz) {
#ifdef EMU_PANEL
    if(!studioDriver)return hz==48000?ASE_OK:ASE_NoClock;
    if constexpr(!digitalDriver) if((hz==176400 || hz==192000))return ASE_OK;
#endif
    return (hz==44100 || hz==48000 || hz==88200 || hz==96000) ? ASE_OK : ASE_NoClock;
}
ASIOError EmuAsioDriver::getSampleRate(ASIOSampleRate* hz) {
    if(!hz) return ASE_InvalidParameter;
    *hz=m_sampleRate;
    return ASE_OK;
}
ASIOError EmuAsioDriver::setSampleRate(ASIOSampleRate hz) {
    if(m_streaming)return ASE_InvalidMode;
    if(canSampleRate(hz)!=ASE_OK) return ASE_NoClock;
    if(m_sampleRate==hz) return ASE_OK;
    if(m_streaming || m_buffers_created) return ASE_InvalidMode;
    m_sampleRate=hz; // applied and read back by start()
    return ASE_OK;
}
ASIOError EmuAsioDriver::getClockSources(ASIOClockSource* c,long* count) {
    if(!c || !count || *count<1) return ASE_InvalidParameter;
    *count=1;
    *c={0,-1,-1,ASIOTrue,"0404 Control Panel"};
    if(m_eng_out){
        const LONG source=InterlockedCompareExchange(&m_eng_out->clockSource,-1,-1);
        if(source==0 || source==1)strcpy_s(c->name,sizeof c->name,source?"External S/PDIF":"Internal");
    }
    return ASE_OK;
}
ASIOError EmuAsioDriver::setClockSource(long n) {return n==0 ? ASE_OK : ASE_NoClock;}
ASIOError EmuAsioDriver::future(long sel,void* arg) {
#ifdef EMU_MULTI
    if(sel==multiSelector){
        if(!m_initialized || m_streaming || !arg)return ASE_InvalidMode;
        *static_cast<MultiStats*>(arg)=m_eng_out->multi;
        return ASE_SUCCESS;
    }
#endif
#if defined(EMU_SHARE) || defined(EMU_MULTI)
    if(sel==bridgeSelector){
        if(studioDriver)return ASE_InvalidMode;
        if(!m_initialized || m_streaming || m_buffers_created || m_sampleRate!=48000)
            return ASE_InvalidMode;
        m_eng_out->bridge=true;
        return ASE_SUCCESS;
    }
    if(sel==shareStatsSelector){
        if(!m_initialized || m_streaming || !arg)return ASE_InvalidMode;
        *static_cast<ShareStats*>(arg)=m_eng_out->shared;
        return ASE_SUCCESS;
    }
#endif
    if(sel==packetLossSelector){
        if(!m_initialized || m_streaming || !arg) return ASE_InvalidMode;
        *static_cast<PacketLoss*>(arg)=m_eng_out->lost;
        return ASE_SUCCESS;
    }
    if(sel==zeroFeedbackSelector){
        if(!m_initialized || m_streaming || !arg) return ASE_InvalidMode;
        *static_cast<unsigned*>(arg)=m_eng_out->zeroFeedback;
        return ASE_SUCCESS;
    }
    if(sel!=statsSelector) return ASE_NotPresent;
    if(!m_initialized || m_streaming) return ASE_InvalidMode;
    auto s=static_cast<RunStats*>(arg);
    if(!s || s->size!=sizeof *s) return ASE_InvalidParameter;
    *s=m_eng_out->stats;
    return ASE_SUCCESS;
}
ASIOError EmuAsioDriver::controlPanel() {
#ifdef EMU_PANEL
    try{return routing::launch()?ASE_OK:ASE_HWMalfunction;}catch(...){return ASE_HWMalfunction;}
#else
    return ASE_NotPresent;
#endif
}

ASIOError EmuAsioDriver::start() {
    if(!m_initialized || !m_buffers_created || m_streaming) return ASE_InvalidMode;
    m_lastError[0]=0;
    auto& e=*m_eng_out;
    if(e.bridge && (m_sampleRate!=48000 || m_buffer_size!=128 || !m_num_inputs || !m_num_outputs))
        return ASE_InvalidMode;
    e.shared={};
    e.multi={};
    e.stats=RunStats{};
    e.zeroFeedback=0;
    e.lost={};
    e.notifyHost=(m_callbacks.asioMessage &&
        m_callbacks.asioMessage(kAsioSelectorSupported,kAsioOverload,nullptr,nullptr))
        ?m_callbacks.asioMessage:nullptr;
    e.notifyResync=(m_callbacks.asioMessage &&
        m_callbacks.asioMessage(kAsioSelectorSupported,kAsioResyncRequest,nullptr,nullptr))
        ?m_callbacks.asioMessage:nullptr;
    e.stats.hz=(unsigned)m_sampleRate;
    e.driver=this;
    e.error[0]=0;
    InterlockedExchange(&e.clockSource,-1);
    e.armed=0;e.skipFrames=0;e.idleRate=-1;
    e.resetAudio=[](void* context){
        auto& self=*static_cast<EmuAsioDriver*>(context);
        // No callback is active here. Drop partial input and both old output
        // halves, retaining the monotonic host clock and next half index.
        self.m_buffer_pos=0;
        if(self.m_num_inputs)self.FifoReset();
        for(long i=0;i<self.m_num_buffer_infos;++i)
            for(auto p:self.m_buffer_infos[i].buffers)if(p)memset(p,0,self.m_buffer_size*sizeof(int32_t));
    };
    e.play=EngineOutCallback;
    e.record=m_num_inputs?EngineInCallback:nullptr;
    m_eng_in=m_num_inputs?&e:nullptr;
    m_in_frame_ch=m_out_frame_ch=outputCount;
    InterlockedExchange64(&m_sample_position,0);
    InterlockedExchange(&m_buffer_idx,0);
    m_buffer_pos=0;
    // Re-start with clean halves. The first two output periods are silent.
    for(long i=0;i<m_num_buffer_infos;++i)
        for(auto ptr : m_buffer_infos[i].buffers) memset(ptr,0,m_buffer_size*sizeof(int32_t));
    if(m_num_inputs) FifoReset();
#ifdef EMU_MULTI
    e.frames=unsigned(m_buffer_size);
    e.blockIO=nullptr;
    if constexpr(!digitalDriver) if(m_sampleRate==48000){
        e.blockIO=[](void* context,const int32_t* src,int32_t* dst){
            auto& host=*static_cast<EmuAsioDriver*>(context);
            long half=host.m_buffer_idx;
#ifdef EMU_PANEL
            auto& engine=*host.m_eng_out;
            auto& meter=engine.mix;
            auto& mix=meter.current;
            if(mix.enabled && !engine.bridge)meter.update(mix,src,unsigned(host.m_buffer_size));
#endif
            for(long c=0;c<host.m_in_info_cap;++c){
                auto channel=host.m_input_infos[c];
                if(!channel)continue;
                auto p=static_cast<int32_t*>(channel->buffers[half]);
#ifdef EMU_PANEL
                if(mix.enabled && !engine.bridge){
                    const float peak=routing::convert(src,p,unsigned(host.m_buffer_size),mix.row(c),meter.last,mix.gain);
                    meter.bus[c]=(std::max)(meter.bus[c],peak);
                    continue;
                }
#endif
                for(long i=0;i<host.m_buffer_size;++i)p[i]=src[i*4+c];
            }
#ifdef EMU_PANEL
            if(mix.enabled && !engine.bridge)meter.finish(mix,unsigned(host.m_buffer_size));
#endif
            auto& stream=*host.m_eng_out;
            const auto advance=stream.skipFrames+(stream.stats.switches++?host.m_buffer_size:0);
            if(advance)InterlockedAdd64(&host.m_sample_position,LONG64(advance));
            stream.skipFrames=0;
            host.FireBufferSwitch();
            for(long c=0;c<2;++c){
                auto channel=c<host.m_out_info_cap?host.m_output_infos[c]:nullptr;
                auto p=channel?static_cast<const int32_t*>(channel->buffers[half]):nullptr;
                for(long i=0;i<host.m_buffer_size;++i)dst[i*2+c]=p?p[i]:0;
            }
            InterlockedExchange(&host.m_buffer_idx,half^1);
        };
    }else if(m_in_info_cap>=4 && m_input_infos && (m_input_infos[2] || m_input_infos[3])){
        strcpy_s(m_lastError,"Backing mix requires 48 kHz");
        return ASE_InvalidMode;
    }
#endif
    e.ready=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    m_stop_event=e.stop=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    m_streaming=true;
    if(e.ready && e.stop)
        m_worker_thread_out=CreateThread(nullptr,0,EmusbkEngine::run,&e,0,nullptr);
    if(m_worker_thread_out) {
        HANDLE wait[]={m_worker_thread_out,e.ready};
        if(WaitForMultipleObjects(2,wait,FALSE,4000)==WAIT_OBJECT_0+1) return ASE_OK;
    }
    strcpy_s(m_lastError,"USB worker did not become ready");
    stop();
    return ASE_HWMalfunction;
}
ASIOError EmuAsioDriver::stop() {
    if(!m_streaming) return ASE_OK;
    auto& e=*m_eng_out;
    if(e.stop) SetEvent(e.stop);
    if(m_worker_thread_out) {
        if(GetThreadId(m_worker_thread_out)==GetCurrentThreadId() ||
           WaitForSingleObject(m_worker_thread_out,5000)!=WAIT_OBJECT_0) {
            m_threads_stuck=1; // do not free live callback storage
            strcpy_s(m_lastError,"USB worker still active. Buffers retained. Retry stop from host thread.");
            return ASE_InvalidMode;
        }
        m_threads_stuck=0;
        CloseHandle(m_worker_thread_out);
        m_worker_thread_out=nullptr;
    }
    if(e.ready) CloseHandle(e.ready);
    if(e.stop) CloseHandle(e.stop);
    e.ready=e.stop=m_stop_event=nullptr;
    m_eng_in=nullptr;
    InterlockedExchange(&e.clockSource,-1);
    m_streaming=false;
    // The stream failure belongs to the preceding run. Once the thread has
    // joined, ASIOStop succeeded. Returning its old error here prevents
    // Pa_CloseStream from calling Close and releasing openAsioDeviceIndex.
    // Keep diagnostics, and still fail above if the thread is actually live.
    if(*e.error) {
        strcpy_s(m_lastError,e.error);
        if(e.bridge) return ASE_HWMalfunction; // existing WDM retry contract
    }
    return ASE_OK;
}

namespace {
class Factory final : public IClassFactory {
    std::atomic<ULONG> refs{1};
public:
    Factory(){++objects;}
    ~Factory(){--objects;}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** p) override {
        if(!p) return E_POINTER;
        *p=nullptr;
        if(id!=IID_IUnknown && id!=IID_IClassFactory) return E_NOINTERFACE;
        *p=static_cast<IClassFactory*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {return ++refs;}
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n=--refs;
        if(!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer,REFIID id,void** p) override {
        if(!p) return E_POINTER;
        *p=nullptr;
        if(outer) return CLASS_E_NOAGGREGATION;
        auto d=new(std::nothrow) EmuAsioDriver;
        if(!d) return E_OUTOFMEMORY;
        auto hr=d->QueryInterface(id,p);
        d->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        if(lock) ++locks; else --locks;
        return S_OK;
    }
};
}
STDAPI DllGetClassObject(REFCLSID id,REFIID iid,void** p) {
    if(!p) return E_POINTER;
    *p=nullptr;
    if(id!=usbAsioId) return CLASS_E_CLASSNOTAVAILABLE;
    auto f=new(std::nothrow) Factory;
    if(!f) return E_OUTOFMEMORY;
    auto hr=f->QueryInterface(iid,p);
    f->Release();
    return hr;
}
STDAPI DllCanUnloadNow() {
    return objects || locks ? S_FALSE : S_OK;
}
