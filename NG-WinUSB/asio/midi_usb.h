// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "winusb_device.h"
#include "midi_bus.h"
namespace midi0404 {
struct Interface {
    WINUSB_INTERFACE_HANDLE h=nullptr;
    ~Interface(){if(h)WinUsb_Free(h);}
    void open(Device& device){
        win(WinUsb_GetAssociatedInterface(device.base,2,&h),"MIDI IF3");
        USB_INTERFACE_DESCRIPTOR desc{};
        win(WinUsb_QueryInterfaceSettings(h,0,&desc),"MIDI alternate");
        need(desc.bInterfaceNumber==3 && !desc.bAlternateSetting && desc.bNumEndpoints==2,"IF3 layout");
        unsigned found=0;
        for(UCHAR i=0;i<2;++i){
            WINUSB_PIPE_INFORMATION pipe{};
            win(WinUsb_QueryPipe(h,0,i,&pipe),"MIDI pipe");
            need(pipe.PipeType==UsbdPipeTypeBulk && pipe.MaximumPacketSize==packet,"MIDI bulk size");
            if(pipe.PipeId==0x05)found|=1;
            if(pipe.PipeId==0x85)found|=2;
        }
        need(found==3,"MIDI endpoints");
    }
};
// Only cancel the specific IF3 request we issued. Never abort the shared
// device or the isochronous audio pipes. Reap before releasing storage.
struct Transfer {
    Device& device;
    WINUSB_INTERFACE_HANDLE h;
    OVERLAPPED ov{};
    UCHAR data[packet]{};
    bool pending=false;
    explicit Transfer(Device& d,Interface& it):device(d),h(it.h){
        ov.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        win(ov.hEvent!=nullptr,"MIDI signal");
    }
    void submit(bool rx,unsigned count){
        need(!pending && count && count<=packet && count%4==0,"MIDI length");
        const auto event=ov.hEvent;ov={};ov.hEvent=event;
        ResetEvent(event);
        const BOOL sent=rx?WinUsb_ReadPipe(h,0x85,data,count,nullptr,&ov):
                           WinUsb_WritePipe(h,0x05,data,count,nullptr,&ov);
        if(!sent)win(GetLastError()==ERROR_IO_PENDING,"MIDI submit");
        pending=true;
        if(sent)SetEvent(event);
    }
    ULONG finish(){
        ULONG n=0;
        win(WinUsb_GetOverlappedResult(device.base,&ov,&n,TRUE),"MIDI completion");
        pending=false;ResetEvent(ov.hEvent);
        need(n<=packet && n%4==0,"MIDI packet framing");
        return n;
    }
    ~Transfer(){
        if(pending){
            CancelIoEx(device.fd,&ov);
            DWORD ignored=0;GetOverlappedResult(device.fd,&ov,&ignored,TRUE);
        }
        CloseHandle(ov.hEvent);
        SecureZeroMemory(data,sizeof data);
    }
};
inline void pump(Device& device,Channel& channel,HANDLE stop,HANDLE yield){
    Interface it;it.open(device);
    Transfer rx(device,it),tx(device,it);
    rx.submit(true,packet);
    Epoch epoch(channel);
    DWORD seq=0,started=0;
    unsigned bytes=0;
    while(channel.active()){
        HANDLE signals[]={stop,yield,tx.ov.hEvent,channel.tx.value,rx.ov.hEvent};
        const auto rc=WaitForMultipleObjects(5,signals,FALSE,40);
        if(rc==WAIT_OBJECT_0 || rc==WAIT_OBJECT_0+1 || !epoch.current())return;
        need(rc!=WAIT_FAILED,"MIDI wait");
        if(tx.pending){
            need(GetTickCount()-started<1200,"MIDI write timeout");
            if(rc==WAIT_OBJECT_0+2){
                need(tx.finish()==bytes,"Short MIDI write");
                epoch.confirm(seq);
            }
        }
        if(!tx.pending && (bytes=epoch.output(tx.data,seq))!=0){
            started=GetTickCount();tx.submit(false,bytes);
        }
        if(rc==WAIT_OBJECT_0+4){
            const auto count=rx.finish();
            if(!epoch.input(rx.data,count))return;
            rx.submit(true,packet);
        }
    }
}
// Service lifetime is nested inside the lifetime of the physical handle.
// The watcher sleeps until the MIDI bridge explicitly signals demand.
struct Worker {
    Device* audio=nullptr;
    Handle stop,thread,unused;
    static DWORD WINAPI run(void* context) noexcept {
        auto& self=*static_cast<Worker*>(context);
        try{
            Names names;
            Channel channel(names);
            Gate gate(names);
            HANDLE wait[]={self.stop.value,channel.enable.value};
            while(WaitForMultipleObjects(2,wait,FALSE,INFINITE)==WAIT_OBJECT_0+1){
                bool retry=false;
                try{
                    if(!channel.active())continue;
                    if(self.audio)pump(*self.audio,channel,self.stop.value,self.unused.value);
                    else if(gate.usb.acquire()){
                        Device idle;idle.verbose=false;
                        idle.open(emu0404::path(emu0404::interfaceId));
                        pump(idle,channel,self.stop.value,gate.yield.value);
                    }
                }catch(...){retry=true;}
                gate.usb.release();
                if(WaitForSingleObject(self.stop.value,retry?350:25)!=WAIT_TIMEOUT)break;
            }
        }catch(...){return 1;}
        return 0;
    }
    void begin(Device* source){
        audio=source;
        stop.set(CreateEventW(nullptr,TRUE,FALSE,nullptr));
        unused.set(CreateEventW(nullptr,TRUE,FALSE,nullptr));
        thread.set(CreateThread(nullptr,0,run,this,0,nullptr));
    }
    ~Worker(){
        if(thread.value){
            SetEvent(stop.value);WaitForSingleObject(thread.value,INFINITE);
        }
    }
};
}
