// SPDX-License-Identifier: GPL-3.0-or-later
// No device enumeration. The production packet codec runs on in-memory slots.
#include "stream_setup.h"
#include <cstdint>
#include "usb_levels.h"
static int pattern(void* ctx,UCHAR* bytes,ULONG count,unsigned frames){
    auto stride=*static_cast<unsigned*>(ctx);
    need(frames*stride==count,"Host frame count");
    for(ULONG j=0;j<count;j++)bytes[j]=UCHAR(31*j+5);
    return 0;
}
static void checkPair(Device& dev){
    const ULONG cap=dev.capacity(),stride=dev.stride();
    for(unsigned fault=0;fault<6;fault++){
        Slot rx;
        rx.device=&dev;rx.count=2;rx.capture=true;
        unsigned written=0;
        for(unsigned j=0;j<2;j++){
            auto& p=rx.parts[j];
            p.Offset=j*cap;p.Length=cap-stride*(j+1);
            memcpy(rx.data+p.Offset,&p.Length,4);
            for(unsigned k=4;k<p.Length;k++)rx.data[p.Offset+k]=UCHAR(written++);
        }
        if(fault==1)rx.data[cap]^=2;
        if(fault==2)rx.parts[0].Length=cap+stride;
        if(fault==3)rx.parts[1].Offset++;
        if(fault==4)rx.parts[0].Status=USBD_STATUS_BABBLE_DETECTED;
        if(fault==5)rx.parts[1].Length=1;
        rx.unpackPair();
        need(rx.packet.Length==(fault?0:written),"Capture validation");
        if(!fault)for(unsigned j=0;j<written;j++)need(rx.data[j]==UCHAR(j),"Capture order");
    }
}
int main(){
    try{
        unsigned peaks[8]{};
        unsigned char input[]={1,0,0,2,0,0,5,0,0,6,0,0,0,0,0x80,1,0,0,1,0,0,1,0,0};
        unsigned char render[]={3,0,0,4,0,0,7,0,0,8,0,0};
        desk::scanPeaks(peaks,input,sizeof input,12,0);
        desk::scanPeaks(peaks,render,sizeof render,12,2);
        desk::scanPeaks(peaks,input,5,6,2);
        need(peaks[0]==0x800000,"Negative full scale");
        for(unsigned j=1;j<8;j++)need(peaks[j]==j+1,"Meter crossfeed");
        constexpr unsigned alts[]={1,3,5,7,9,10,11,13,15,16};
        constexpr unsigned caps[]={274,298,538,586,538,586,544,592,544,592};
        for(unsigned i=0;i<10;i++){
            Device d;d.digital=i>=6;d.target=UCHAR(i%6);
            const auto alt=selectedAlt(d);
            need(alt==alts[i]&&d.capacity()==caps[i]&&clock_start(alt),"Alt");
            auto stride=d.stride();
            const auto rate=hz[d.target];
            const unsigned steps=d.packets()*1000;
            const auto raw=rate/steps*65536u+(rate%steps)*(64000u/steps);
            uint64_t frames=0;
            Slot tx;tx.device=&d;tx.count=d.packets();
            tx.ov.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
            for(unsigned n=0;n<2000;n++){
                need(clock_feedback(reinterpret_cast<const UCHAR*>(&raw))!=0,"Feedback");
                tx.prepare(pattern,&stride);
                frames+=tx.length/stride;
                const auto cap=d.capacity();
                need(tx.wireLength<=cap*tx.count,"Capacity");
                for(unsigned j=0;j<tx.length;j++){
                    const unsigned off=j+((tx.count==2&&j>=cap-4)?4u:0u);
                    need(tx.data[off]==UCHAR(31*j+5),"OUT interleave");
                }
            }
            printf("alt %u, %u Hz x %u, frames %llu\n",unsigned(alt),rate,stride/3,frames);
            need(frames==rate*2,"Clock drift");
            if(d.packets()==2)checkPair(d);
        }
        Device d;d.digital=true;
        for(UCHAR t:{UCHAR(4),UCHAR(5)}){
            d.target=t;
            try{(void)selectedAlt(d);return 3;}catch(const std::runtime_error&){}
        }
        return 0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 2;}
}
