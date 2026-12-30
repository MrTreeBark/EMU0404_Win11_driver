// SPDX-License-Identifier: GPL-3.0-or-later
// Offline-only. Linked to the same ASIO driver objects with no WinUSB backend.
// Known PCM lives here exclusively. Hardware host always outputs zeros.
#include "emusbk_asio.h"
#include "session.h"
#include <cstdio>

namespace {
constexpr unsigned block=preferredFrames, iterations=777, reserve=48*fifoMs;
constexpr unsigned lanes=digitalDriver?4:2;
#ifdef EMU_DIGITAL
ASIOBufferInfo buf[8]={{1,3,{}},{0,1,{}},{0,3,{}},{1,0,{}},{0,0,{}},{1,2,{}},{0,2,{}},{1,1,{}}};
#else
ASIOBufferInfo buf[4]={{0,1,{}},{1,0,{}},{0,0,{}},{1,1,{}}};
#endif
unsigned callbacks=0, faults=0;
unsigned sample(unsigned frame, unsigned lane) {
    constexpr unsigned edge[]={0,1,0x7fffff,0x800000,0xffffff,0x123456,0xabcdef};
    if(frame<7) return edge[(frame+lane)%7];
    return (frame*2654435761u+lane*33493u)&0xffffff;
}
void host(long idx, ASIOBool direct) {
    if(idx!=long(callbacks%2) || !direct) {++faults;return;}
    for(auto& c:buf) {
        auto slot=static_cast<uint32_t*>(c.buffers[idx]);
        for(unsigned j=0;j<block;++j) {
            unsigned frame=callbacks*block+j;
            if(c.isInput) {
                unsigned expected=frame<reserve?0:sample(frame-reserve,c.channelNum);
                faults+=(slot[j]!=(expected<<8));
            } else {
                faults+=(slot[j]!=0);
                slot[j]=sample(frame,c.channelNum+2)<<8;
            }
        }
    }
    ++callbacks;
}
}
bool EmusbkEngine::present(char*) {return true;}
DWORD WINAPI EmusbkEngine::run(void* context) {
    auto& e=*static_cast<EmusbkEngine*>(context);
    e.blockIO=nullptr; // This fixture exercises the direct USB callbacks only.
    constexpr unsigned width=48;
    UCHAR pcm[width*3*lanes]{};
    for(unsigned i=0;i<iterations;++i) {
        unsigned base=i*width;
        for(unsigned j=0;j<width*lanes;++j) {
            unsigned x=sample(base+j/lanes,j%lanes);
            for(unsigned k=0;k<3;++k) pcm[3*j+k]=UCHAR(x>>(8*k));
        }
        faults+=e.record(e.driver,pcm,sizeof pcm,width)!=0;
        memset(pcm,0x5a,sizeof pcm);
        faults+=e.play(e.driver,pcm,sizeof pcm,width)!=0;
        for(unsigned j=0;j<width*lanes;++j) {
            unsigned frame=base+j/lanes;
            unsigned x=frame<block*2?0:sample(frame-block*2,2+j%lanes);
            for(unsigned k=0;k<3;++k) faults+=pcm[3*j+k]!=UCHAR(x>>(8*k));
        }
    }
    SetEvent(e.ready);
    WaitForSingleObject(e.stop,3000);
    return 0;
}
int main() {
    EmuAsioDriver driver;
    ASIOCallbacks cb{host,nullptr,nullptr,nullptr};
    if(!driver.init(nullptr) || driver.setSampleRate(48000)!=ASE_OK || driver.createBuffers(buf,2*lanes,block,&cb)!=ASE_OK) return 1;
    long in=0,out=0;
    long expectedIn=long(block+reserve);
#ifdef EMU_PANEL
    const auto measured=routing::measured(48000,block);
    if constexpr(!digitalDriver) if(routing::load().compensate() && measured>long(block+48*depth))
        expectedIn=measured-long(block+48*depth);
#endif
    if(driver.getLatencies(&in,&out)!=ASE_OK || in!=expectedIn ||
       out!=long(block+48*depth)) return 4;
    for(unsigned i=0;i<2;++i) {
        callbacks=0;
        if(driver.start()!=ASE_OK || driver.stop()!=ASE_OK) return 2;
        RunStats s;
        if(driver.future(statsSelector,&s)!=ASE_SUCCESS || s.missing || s.overruns ||
           callbacks!=(iterations*48-1)/block || s.switches!=callbacks) return 3;
        printf("offline S24LE-L/R shuffled channels pass=%u packets=%u callbacks=%u faults=%u\n",
            i+1,iterations,callbacks,faults);
    }
    return faults || driver.disposeBuffers()!=ASE_OK;
}
