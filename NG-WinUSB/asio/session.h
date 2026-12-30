// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "contract.h"
#include "health.h"
namespace life0404 {struct Watch;}
#ifdef EMU_PANEL
#include "panel_config.h"
#include "mix_meter.h"
#endif
// Single duplex handle implementing the physical NG driver's EmusbkEngine.
// Host accesses stats only after the worker has been joined.
struct EmusbkEngine {
#ifdef EMU_PANEL
    routing::Config prefs{};
    routing::Mix mix;
#endif
    using Callback = int (*)(void*,unsigned char*,unsigned long,unsigned int);
    health::View health;
    uint64_t skipFrames=0;
    RunStats stats;
    ShareStats shared;
    MultiStats multi;
    bool bridge=false;
    unsigned frames=0;
    int idleRate=-1; // hardware rate before the first epoch of this stream
    void (*blockIO)(void*,const int32_t*,int32_t*)=nullptr;
    unsigned zeroFeedback=0;
    PacketLoss lost;
    long (*notifyHost)(long,long,void*,double*)=nullptr; // kAsioOverload = 15
    long (*notifyResync)(long,long,void*,double*)=nullptr; // kAsioResyncRequest
    life0404::Watch* watch=nullptr;
    void (*resetAudio)(void*)=nullptr;
    void* driver=nullptr;
    Callback record=nullptr, play=nullptr;
    HANDLE ready=nullptr, stop=nullptr;
    volatile LONG armed=0,clockSource=-1;
    char error[124]={};
    static bool present(char* message);
    static DWORD WINAPI run(void* arg);
};
