// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "winusb_device.h"
#include <cmath>
#include <avrt.h>
namespace {
constexpr unsigned hz[]={44100,48000,88200,96000,176400,192000};
constexpr wchar_t projectId[]=L"{57493c49-feed-4b6e-8ef4-f4c1bda188eb}";
static inline void idle(Device& d){
    for(auto h:{d.in,d.out}){
        UCHAR a=255;
        win(WinUsb_GetCurrentAlternateSetting(h,&a),"idle readback");
        need(a==0,"Audio alt did not return to zero");
    }
}
static inline void parkBoth(Device& d){
    if(d.changed){
        win(WinUsb_SetCurrentAlternateSetting(d.out,0),"stop IF1");
        d.changed=false;
    }
    if(d.inputChanged){
        win(WinUsb_SetCurrentAlternateSetting(d.in,0),"stop IF2");
        d.inputChanged=false;
    }
    idle(d);
}
static UCHAR selectedAlt(const Device& d){
    if(d.digital){
        constexpr UCHAR alt[]={11,13,15,16};
        need(d.target<4,"Unsupported S/PDIF mode");
        return alt[d.target];
    }
    need(d.target<6,"Unknown rate");
    return static_cast<UCHAR>(d.target<4?1+2*d.target:5+d.target);
}
static inline void selectPath(Device& d,bool input){
    auto h=input?d.in:d.out;
    UCHAR a=selectedAlt(d),active=0;
    win(WinUsb_SetCurrentAlternateSetting(h,a),input?"enable IF2":"enable IF1");
    (input?d.inputChanged:d.changed)=true;
    win(WinUsb_GetCurrentAlternateSetting(h,&active),"read active alt");
    need(active==a,"Unexpected active alternate");
    USB_INTERFACE_DESCRIPTOR desc={};
    win(WinUsb_QueryInterfaceSettings(h,a,&desc),"read endpoint count");
    need(desc.bNumEndpoints==(input?1:2) && desc.bInterfaceNumber==(input?2:1),"Incorrect endpoint layout");
    unsigned mask=0;
    for(UCHAR i=0;i<desc.bNumEndpoints;++i){
        WINUSB_PIPE_INFORMATION_EX p={};
        win(WinUsb_QueryPipeEx(h,a,i,&p),"verify streaming pipe");
        need(p.Interval==((d.packets()==2 && p.PipeId!=0x81)?3:4) && p.PipeType==UsbdPipeTypeIsochronous,"Unexpected interval");
        if(p.PipeId==(input?0x82:1) && p.MaximumBytesPerInterval==d.capacity()) mask|=1;
        if(!input && p.PipeId==0x81 && p.MaximumBytesPerInterval==4) mask|=2;
    }
    need(mask==(input?1u:3u),"Unexpected pipe capacity");
}
static inline void setRate(Device& d){
#ifdef EMU_PANEL
    if(d.expectedClock){d.check_clocks(true);return;}
#endif
    need(d.inputChanged && !d.changed && d.clock(true)==0,"Expected internal clock and inactive playback");
    d.clock(false,true);
    // Allow PLL settling, then demand two matching independent readbacks.
    Sleep(60);
    d.check_clocks(true);
    Sleep(30);
    d.check_clocks(true);
}
struct AudioTask {
    HANDLE registration=nullptr;
    explicit AudioTask(bool use){
        if(use){
            DWORD index=0;
            registration=AvSetMmThreadCharacteristicsW(L"Pro Audio",&index);
            win(registration!=nullptr,"MMCSS Pro Audio");
        }
    }
    ~AudioTask(){
        if(registration && !AvRevertMmThreadCharacteristics(registration))
            fprintf(stderr,"MMCSS release failed: %lu\n",GetLastError());
    }
};
}
