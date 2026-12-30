// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "health.h"
#include "../device_0404.h"
#include <powrprof.h>
#include <atomic>
#pragma comment(lib,"cfgmgr32.lib")
#pragma comment(lib,"powrprof.lib")

namespace life0404 {
// Callbacks only publish an epoch and signal an event. USB handles, ASIO
// buffers, unregistration and re-enumeration stay on the owning worker.
inline ULONGLONG awakeMillis() noexcept {
    ULONGLONG t=0;
    return QueryUnbiasedInterruptTime(&t)?t/10000:GetTickCount64();
}
struct Watch {
    HANDLE wake=nullptr;
    HCMNOTIFICATION plug=nullptr;
    HPOWERNOTIFY power=nullptr;
    DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS params{};
    std::atomic<LONG> epoch{0};
    std::atomic<bool> asleep{false};
    LONG accepted=0;
    std::wstring identity;
    bool (*testPresent)()=nullptr;
    Watch(){
        wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(!wake)throw std::runtime_error("Lifecycle event");
    }
    Watch(const Watch&)=delete;
    ~Watch(){
        if(plug)CM_Unregister_Notification(plug);
        if(power)PowerUnregisterSuspendResumeNotification(power);
        CloseHandle(wake);
    }
    void changed() noexcept {epoch.fetch_add(1);SetEvent(wake);}
    static DWORD CALLBACK device(HCMNOTIFICATION,void* context,CM_NOTIFY_ACTION action,
                       PCM_NOTIFY_EVENT_DATA,DWORD) noexcept {
        if(action==CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL || action==CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL)
            static_cast<Watch*>(context)->changed();
        return ERROR_SUCCESS;
    }
    static ULONG CALLBACK energy(void* context,ULONG type,void*) noexcept {
        auto& self=*static_cast<Watch*>(context);
        if(type==PBT_APMSUSPEND){
            self.asleep=true;self.changed();
        }else if(type==PBT_APMRESUMEAUTOMATIC || type==PBT_APMRESUMECRITICAL ||
                 (type==PBT_APMRESUMESUSPEND && self.asleep.load())){
            self.asleep=false;self.changed();
        }
        return ERROR_SUCCESS;
    }
    void subscribe(){
        CM_NOTIFY_FILTER f{};f.cbSize=sizeof f;f.FilterType=CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
        f.u.DeviceInterface.ClassGuid=emu0404::interfaceId;
        if(CM_Register_Notification(&f,this,device,&plug)!=CR_SUCCESS)throw std::runtime_error("PnP subscription failed");
        params.Callback=energy;params.Context=this;
        if(PowerRegisterSuspendResumeNotification(DEVICE_NOTIFY_CALLBACK,&params,&power)!=ERROR_SUCCESS)
            throw std::runtime_error("Power subscription failed");
        const auto initial=epoch.load();
        if(!available())throw std::runtime_error("0404 is not ready");
        accepted=initial;
    }
    bool available() noexcept {
        if(asleep.load())return false;
        if(testPresent)return testPresent();
        try {emu0404::path(emu0404::interfaceId,&identity);return true;}
        catch(...){return false;}
    }
    bool invalid()const noexcept{return epoch.load()!=accepted || asleep.load();}
    void check()const{if(invalid())throw std::runtime_error("USB device or power state changed");}
    bool resume(HANDLE stop){
        HANDLE handles[]={stop,wake};
        // Sleep without polling in the normal streaming path. During an
        // outage, allow the composite parent and the WinUSB GUID to settle.
        DWORD delay=150;
        for(;;){
            DWORD r=WaitForMultipleObjects(2,handles,FALSE,delay);
            if(r==WAIT_OBJECT_0)return false;
            if(r==WAIT_OBJECT_0+1){delay=150;continue;}
            if(r!=WAIT_TIMEOUT)throw std::runtime_error("Wait for reconnect");
            const auto before=epoch.load();
            if(available() && before==epoch.load() && !asleep.load()){
                accepted=before;return WaitForSingleObject(stop,0)==WAIT_TIMEOUT;
            }
            delay=1000;
        }
    }
};
// Only retry a connection that was actually streaming. Normal startup
// errors and persistent transport faults must remain visible to the host.
template<typename E,typename Run>
void exclusive(E& s,Watch& watch,Run run){
    bool connected=false;
    unsigned transient=0;
    for(;;){
        try{
            if(WaitForSingleObject(s.stop,0)==WAIT_OBJECT_0)return;
            run();
            return;
        }catch(const std::exception&){
            if(WaitForSingleObject(s.stop,0)==WAIT_OBJECT_0)return;
            if(s.armed){connected=true;transient=0;}
            if(!connected)throw;
            if(!watch.invalid() && watch.available()){
                // The completion may beat the removal notification.
                HANDLE ev[]={s.stop,watch.wake};
                if(WaitForMultipleObjects(2,ev,FALSE,250)==WAIT_OBJECT_0)return;
                if(!watch.invalid() && watch.available() && (++transient>3 || s.armed))throw;
            }
            s.health.event(health::detached);
            if(!watch.resume(s.stop))return;
            if(WaitForSingleObject(s.stop,0)==WAIT_OBJECT_0)return;
            s.armed=0;
            // Each clock epoch needs fresh, independently validated feedback.
            // Retain the host's monotonic timeline and cumulative diagnostics.
            s.stats.feedback=s.stats.stale=s.stats.startupErrors=s.stats.abnormalStart=0;
            s.stats.feedbackGap=s.stats.rateRead=s.stats.restored=0;
            if(s.resetAudio)s.resetAudio(s.driver);
            ++s.shared.handoffs;
            s.health.event(health::restart);
            if(s.notifyResync)s.notifyResync(5,0,nullptr,nullptr);
            else if(s.notifyHost)s.notifyHost(15,0,nullptr,nullptr);
        }
    }
}
}
