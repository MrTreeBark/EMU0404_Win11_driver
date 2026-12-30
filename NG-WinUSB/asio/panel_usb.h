// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "share.h"
#include "usb_levels.h"
// Called only in the USB owner, or when an exclusive idle handle can be acquired.
// The UI sees peak levels, never audio samples, pointers or an arbitrary USB API.
namespace desk {
using share0404::read;
struct Data {
    volatile LONG hz,limiter,serial,peak[8],loss,request,clients;
    volatile LONG clock,format,detected,locked,src,firmware,answer,watch,channels;
};
static_assert(sizeof(Data)==92);
struct View {
    share0404::Handle section;
    Data* state=nullptr;
    void open(bool create){
        share0404::Access a;
        auto name=a.name+L"v7.status";
        HANDLE h=create?CreateFileMappingW(INVALID_HANDLE_VALUE,&a.sa,PAGE_READWRITE,0,sizeof(Data),name.c_str()):
                        OpenFileMappingW(FILE_MAP_WRITE,FALSE,name.c_str());
        if(!h)return;
        section.set(h);
        state=static_cast<Data*>(MapViewOfFile(h,FILE_MAP_WRITE,0,0,sizeof(Data)));
    }
    ~View(){if(state)UnmapViewOfFile(state);}
};
// Only EU13 clock, EU14 S/PDIF format and EU15 limiter have SET paths.
inline LONG reg(Device& d,UCHAR unit,UCHAR selector,int value=-1){
    if(value!=-1 && !((unit==13 && selector==2 && (value==0||value==1)) ||
                      (unit==14 && selector==5 && (value==1||value==3)) ||
                      (unit==15 && selector==3 && (value==0||value==1))))return -1;
    WINUSB_SETUP_PACKET q{};
    q.RequestType=value<0?0xa1:0x21;q.Request=value<0?0x81:1;
    q.Index=USHORT(unit<<8);q.Value=USHORT(selector<<8);
    q.Length=unit==14 && selector==2?4:1;
    ULONG b=value<0?0:ULONG(value),actual=0;
    if(!WinUsb_ControlTransfer(d.base,q,reinterpret_cast<PUCHAR>(&b),q.Length,&actual,nullptr) ||
        actual!=q.Length || b>384000)return -1;
    return LONG(b);
}
inline LONG firmware(Device& d){
    WINUSB_SETUP_PACKET q{};q.RequestType=0xc3;q.Request=1;q.Length=32;
    UCHAR data[32]{};ULONG actual=0;
    if(!WinUsb_ControlTransfer(d.base,q,data,32,&actual,nullptr)||actual<8)return -1;
    return 100*data[7]+data[6];
}
inline void digital(Device& d,Data& s){
    InterlockedExchange(&s.detected,reg(d,14,2));
    InterlockedExchange(&s.locked,reg(d,14,3));
    InterlockedExchange(&s.src,reg(d,14,4));
}
inline void inspect(Device& d,Data& s){
    InterlockedExchange(&s.limiter,reg(d,15,3));
    InterlockedExchange(&s.clock,reg(d,13,2));
    InterlockedExchange(&s.format,reg(d,14,5));
    digital(d,s);
}
inline bool change(Device& d,int action){
    if(action<2||action>7)return false;
    const UCHAR unit=action<4?15:action<6?14:13;
    const UCHAR selector=unit==15?3:unit==14?5:2;
    const LONG old=reg(d,unit,selector),target=unit==14?(action==4?1:3):(action&1);
    if(unit==14?(old!=1&&old!=3):(old!=0&&old!=1))return false;
    if(old==target)return true;
    if(action==7){
        const auto rate=d.clock(false);
        if(rate>3 || reg(d,14,2)!=LONG(hz[rate]))return false;
        Sleep(25);
        if(reg(d,14,2)!=LONG(hz[rate]))return false;
    }
    const bool sent=reg(d,unit,selector,target)>=0;
    Sleep(unit==13?130:15);
    if(sent && reg(d,unit,selector)==target &&
       (action!=7 || reg(d,14,3)==1))return true;
    reg(d,unit,selector,old);
    return false;
}
inline void idleRate(Device& d,UCHAR target){
    need(target<6 && d.clock(true)==0,"Stop external sync before changing rate");
    UCHAR before=d.clock(false);
    need(before<6,"Unknown initial clock");
    if(before==target)return;
    auto apply=[&](UCHAR r){d.target=r;selectPath(d,true);setRate(d);parkBoth(d);d.check_clocks(true);};
    try{apply(target);}catch(...){parkBoth(d);apply(before);throw;}
}
struct Live {
    View view;
    Device& device;
    share0404::Handle end,worker;
    unsigned levels[8]{};
    unsigned window=0;
    static DWORD WINAPI run(void* ctx){
        auto& self=*static_cast<Live*>(ctx);
        Data& s=*self.view.state;
        unsigned polls=0;
        while(WaitForSingleObject(self.end.value,25)==WAIT_TIMEOUT){
            const auto code=read(s.request);
            if(code>0){
                bool ok=false;
                try{
                    ok=code==1||(code<=5 && change(self.device,code));
                    inspect(self.device,s);
                }catch(...){ok=false;}
                InterlockedExchange(&s.answer,ok?1:-1);
                InterlockedExchange(&s.request,0);
            }else if(++polls%32==0 && GetTickCount()-DWORD(read(s.watch))<2000)digital(self.device,s);
        }
        return 0;
    }
    Live(Device& d,unsigned rate,bool active):device(d){
        if(!active)return;
        try{
            view.open(true);
            if(!view.state)return;
            auto& s=*view.state;
            InterlockedExchange(&s.hz,0);InterlockedExchange(&s.request,0);
            InterlockedExchange(&s.serial,0);InterlockedExchange(&s.clients,1);
            InterlockedExchange(&s.loss,0);
            for(auto& peak:s.peak)InterlockedExchange(&peak,0);
            InterlockedExchange(&s.channels,d.digital?4:2);
            inspect(d,s);
            InterlockedExchange(&s.firmware,firmware(d));
            end.set(CreateEventW(nullptr,TRUE,FALSE,nullptr));
            worker.set(CreateThread(nullptr,0,run,this,0,nullptr));
            InterlockedExchange(&s.hz,LONG(rate));
        }catch(...){/* panel failure must not stop audio */}
    }
    ~Live(){
        if(view.state)InterlockedExchange(&view.state->hz,0);
        if(worker.value){SetEvent(end.value);WaitForSingleObject(worker.value,INFINITE);}
    }
    void measure(const unsigned char* in,unsigned count,const unsigned char* out,unsigned len,unsigned lost,unsigned clients){
        if(!worker.value)return;
        scanPeaks(levels,in,count,device.stride(),0);
        scanPeaks(levels,out,len,device.stride(),2);
        if(++window>=45){
            window=0;auto& s=*view.state;
            for(unsigned i=0;i<8;i++){InterlockedExchange(&s.peak[i],LONG(levels[i]));levels[i]=0;}
            InterlockedExchange(&s.loss,LONG(lost));
            InterlockedExchange(&s.clients,LONG(clients));
            InterlockedIncrement(&s.serial);
        }
    }
};
}
