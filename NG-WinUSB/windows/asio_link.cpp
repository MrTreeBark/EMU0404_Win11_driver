// SPDX-License-Identifier: GPL-3.0-or-later
// Native ASIO callbacks never call Go, allocate or wait for the OS audio client.
#include "emusbk_iasio.h"
#include "contract.h"
#include "install_path.h"
#include <atomic>
#include <cstring>
#include <avrt.h>
#pragma comment(lib,"avrt.lib")
#ifdef EMU_MEASUREMENT
void markAsio(const unsigned char* src);
#endif

namespace {
constexpr unsigned block=128, bytes=block*6, capacity=16;
struct Queue {
    alignas(64) std::atomic<unsigned> head{0};
    unsigned char headPadding[64-sizeof(head)]{};
    alignas(64) std::atomic<unsigned> tail{0};
    unsigned char tailPadding[64-sizeof(tail)]{};
    unsigned char slots[capacity][bytes]{};
    bool push(const void* src){
        auto h=head.load(std::memory_order_relaxed);
        if(h-tail.load(std::memory_order_acquire)>=capacity)return false;
        memcpy(slots[h%capacity],src,bytes);
        head.store(h+1,std::memory_order_release);return true;
    }
    bool pop(void* dst){
        auto t=tail.load(std::memory_order_relaxed);
        if(head.load(std::memory_order_acquire)==t)return false;
        memcpy(dst,slots[t%capacity],bytes);
        tail.store(t+1,std::memory_order_release);return true;
    }
    void reset(){head=0;tail=0;SecureZeroMemory(slots,sizeof slots);}
} incoming,outgoing;
ASIOBufferInfo io[4]={{1,0,{}},{1,1,{}},{0,0,{}},{0,1,{}}};
IASIO* driver=nullptr;
HANDLE ready=nullptr;
unsigned drops=0,starves=0;
HANDLE task=nullptr;
bool verify=false;
uint64_t matched=0,unexpectedBlocks=0;
long message(long,long,void*,double*){return 0;}
void process(long idx,ASIOBool){
    if(idx!=0 && idx!=1){++drops;return;}
    unsigned char in[bytes],out[bytes]{};
    if(!outgoing.pop(out)) ++starves;
    if(verify){
        for(unsigned j=0;j<bytes;j+=6){
            if(out[j]==3 && out[j+1]==0 && out[j+2]==0 && out[j+3]==249 &&
               out[j+4]==255 && out[j+5]==255) ++matched;
            else if(out[j] || out[j+1] || out[j+2] || out[j+3] || out[j+4] || out[j+5])++unexpectedBlocks;
        }
        memset(out,0,sizeof out);
    }
    for(unsigned ch=0;ch<2;ch++){
        auto src=static_cast<const uint32_t*>(io[ch].buffers[idx]);
        auto dst=static_cast<uint32_t*>(io[ch+2].buffers[idx]);
        for(unsigned j=0;j<block;j++){
            auto pos=j*6+ch*3;
            auto sample=src[j];
            in[pos]=static_cast<unsigned char>(sample>>8);
            in[pos+1]=static_cast<unsigned char>(sample>>16);
            in[pos+2]=static_cast<unsigned char>(sample>>24);
            dst[j]=(uint32_t(out[pos])<<8)|(uint32_t(out[pos+1])<<16)|(uint32_t(out[pos+2])<<24);
        }
    }
#ifdef EMU_MEASUREMENT
    markAsio(in);
#endif
    if(!incoming.push(in)) ++drops;
    SetEvent(ready);
}
ASIOCallbacks cb{process,nullptr,message,nullptr};
void cleanup(){
    if(task){AvRevertMmThreadCharacteristics(task);task=nullptr;}
    if(driver){driver->disposeBuffers();driver->Release();driver=nullptr;}
    if(ready){CloseHandle(ready);ready=nullptr;}
    incoming.reset();outgoing.reset();
    CoUninitialize();
}
}
#define API extern "C" __declspec(dllexport) unsigned WINAPI
API Start0404(unsigned check){
    if(driver || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 1;
    auto hr=CoCreateInstance(usbAsioId,nullptr,CLSCTX_INPROC_SERVER,usbAsioId,(void**)&driver);
    if(FAILED(hr) || !driver){cleanup();return 2;}
    wchar_t path[MAX_PATH]{},installed[MAX_PATH]{};
    auto mod=GetModuleHandleW(L"emu0404_winusb_asio.dll");
    if(!mod || !GetModuleFileNameW(mod,path,MAX_PATH) ||
       !location0404::registered(installed,false,true) || _wcsicmp(path,installed) ||
       driver->getDriverVersion()!=EMU_DRIVER_MAJOR){cleanup();return 3;}
    if(!driver->init(nullptr) || driver->setSampleRate(48000)!=ASE_OK){cleanup();return 4;}
    if(driver->future(bridgeSelector,nullptr)!=ASE_SUCCESS){cleanup();return 4;}
    ready=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if(!ready || driver->createBuffers(io,4,block,&cb)!=ASE_OK){cleanup();return 5;}
    drops=starves=0;
    verify=check!=0;matched=unexpectedBlocks=0;
    DWORD taskIndex=0;
    task=AvSetMmThreadCharacteristicsW(L"Audio",&taskIndex);
    unsigned char zero[bytes]{};
    for(unsigned j=0;j<3;j++) outgoing.push(zero);
    if(driver->start()!=ASE_OK){cleanup();return 6;}
    return 0;
}
API Pull0404(void* pcm){
    if(incoming.pop(pcm))return bytes;
    // Let the UAC clock advance while the physical handle changes owners.
    if(WaitForSingleObject(ready,5)==WAIT_OBJECT_0 && incoming.pop(pcm))return bytes;
    return 0;
}
API Push0404(const void* pcm){return outgoing.push(pcm)?bytes:0;}
API Stop0404(uint64_t* counters){
    if(!driver)return 1;
    const auto stopped=driver->stop();
    if(stopped!=ASE_OK && stopped!=ASE_HWMalfunction)return 1;
    RunStats stats;
    PacketLoss loss;
    bool ok=driver->future(statsSelector,&stats)==ASE_SUCCESS &&
            driver->future(packetLossSelector,&loss)==ASE_SUCCESS;
    uint64_t result[]={stats.switches,stats.rateRead,stats.restored,stats.missing,stats.overruns,
        loss.packets,loss.frames,stats.nonzeroOut,drops,starves,matched,unexpectedBlocks};
    memcpy(counters,result,sizeof result);
    cleanup();return stopped==ASE_HWMalfunction?3:(ok?0:2);
}
