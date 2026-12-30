// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "share.h"
// Per login, no PCM, host names or persistent logs. Never wait on the audio thread.
namespace health {
enum Reason : LONG { gap=1, restart, playback, timeout, transport, occupied, usbLoss, feedback, detached };
struct Stats {
    volatile LONG missing, gaps, resets, late, errors, loss, last, tick;
    volatile LONG seen[6], kind[6], frames[6];
};
static_assert(sizeof(Stats)==26*sizeof(LONG));
struct View {
    share0404::Handle section;
    Stats* mem=nullptr;
    int slot=-1;
    void open() noexcept {
        if(mem)return;
        try{
            share0404::Access a;
            auto id=a.name+L"health64";
            if(!section.value)section.set(CreateFileMappingW(INVALID_HANDLE_VALUE,&a.sa,PAGE_READWRITE,0,sizeof(Stats),id.c_str()));
            mem=static_cast<Stats*>(MapViewOfFile(section.value,FILE_MAP_WRITE,0,0,sizeof(Stats)));
        }catch(...){}
    }
    void start(int id,int kind,unsigned frames){
        open();slot=id;
        if(!mem)return;
        InterlockedExchange(&mem->kind[id],kind);
        InterlockedExchange(&mem->frames[id],LONG(frames));beat();
    }
    void beat(){if(mem && slot>=0)InterlockedExchange(&mem->seen[slot],LONG(GetTickCount()));}
    void stop(){if(mem && slot>=0)InterlockedExchange(&mem->seen[slot],0);slot=-1;}
    void event(Reason reason,unsigned frames=0){
        if(!mem)return;
        if(frames)InterlockedExchangeAdd(&mem->missing,LONG(frames));
        if(reason==gap)InterlockedIncrement(&mem->gaps);
        else if(reason==restart)InterlockedIncrement(&mem->resets);
        else if(reason==playback)InterlockedIncrement(&mem->late);
        else if(reason==detached){} // the successful handoff is counted separately
        else if(reason==usbLoss)InterlockedIncrement(&mem->loss);
        else InterlockedIncrement(&mem->errors);
        InterlockedExchange(&mem->last,reason);
        InterlockedExchange(&mem->tick,LONG(GetTickCount()));
    }
    ~View(){stop();if(mem)UnmapViewOfFile(mem);}
};
struct End { View& data; ~End(){data.stop();} };
inline Reason classify(const char* what){
    if(strstr(what,"power state changed") || strstr(what,"0404 is not ready"))return detached;
    if(strstr(what,"feedback") || strstr(what,"FB "))return feedback;
    if(strstr(what,"in use") || strstr(what,"other ASIO") || strstr(what,"slot"))return occupied;
    if(strstr(what,"stopped") || strstr(what,"unavailable"))return timeout;
    return transport;
}
}
