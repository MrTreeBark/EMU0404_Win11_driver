// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "share.h"
#include "panel_config.h"
namespace routing {
struct Meter {
    volatile LONG pid,seen,kind,sequence,config,knob[4],source[4],bus[4],clip;
};
static_assert(sizeof(Meter)==72);
using share0404::read;
struct Controls {
    share0404::Handle section;
    Meter* slots=nullptr;
    void open(bool create){
        if(slots)return;
        share0404::Access a;
        auto name=a.name+L"v6.inputs";
        HANDLE h=create?CreateFileMappingW(INVALID_HANDLE_VALUE,&a.sa,PAGE_READWRITE,0,sizeof(Meter)*4,name.c_str()):
                        OpenFileMappingW(FILE_MAP_WRITE,FALSE,name.c_str());
        if(!h)return;
        section.set(h);slots=static_cast<Meter*>(MapViewOfFile(h,FILE_MAP_WRITE,0,0,sizeof(Meter)*4));
    }
    ~Controls(){if(slots)UnmapViewOfFile(slots);}
};
struct Mix {
    Config current;
    Controls view;
    Meter* m=nullptr;
    LONG version=0;
    float src[4]{},bus[4]{},last[4]{1,1,1,1};
    unsigned samples=0;
    void start(Config& cfg,unsigned index){
        current=cfg;
        if(!cfg.enabled||!index||index>4)return;
        auto latest=load();
        if(latest.enabled){
            current.word=(current.word&0xffff0000u)|(latest.word&65535);
            for(int i=0;i<4;i++)current.gain[i]=latest.gain[i];
        }
        for(int i=0;i<4;i++){last[i]=current.gain[i];src[i]=bus[i]=0;}
        samples=0;
        try{
            view.open(true);if(!view.slots)return;
            m=view.slots+index-1;
            version=read(m->sequence);
            InterlockedExchange(&m->clip,0);
            InterlockedExchange(&m->kind,cfg.audacity?2:1);
            InterlockedExchange(&m->pid,LONG(GetCurrentProcessId()));
        }catch(...){/* metering must not block streaming */}
    }
    void stop(){if(m){InterlockedExchange(&m->pid,0);m=nullptr;}}
    void update(Config& cfg,const int32_t* data,unsigned frames){
        if(!m)return;
        LONG seq=read(m->sequence);
        if(seq!=version && !(seq&1)){
            auto word=unsigned(read(m->config));
            float gain[4]{};
            for(int i=0;i<4;++i)gain[i]=float(read(m->knob[i]))/16777216.f;
            if(seq==read(m->sequence)){
                if(cfg.audacity || (word&(1<<21))){
                    cfg.word=(cfg.word&0xffff0000u)|(word&65535);
                    for(int i=0;i<4;i++)cfg.gain[i]=gain[i];
                }else{cfg.word=(cfg.word&0xffff0000u)|studio;for(auto& x:cfg.gain)x=1;}
                version=seq;
            }
        }
        for(unsigned j=0;j<frames;j++)for(int i=0;i<4;i++)
            src[i]=(std::max)(src[i],float(std::abs(data[4*j+i]/2147483648.)));
    }
    void finish(const Config& cfg,unsigned frames){
        for(int i=0;i<4;i++)last[i]=cfg.gain[i];
        if(!m)return;
        samples+=frames;
        if(samples<2048)return;
        samples=0;
        for(int i=0;i<4;i++){
            InterlockedExchange(&m->source[i],LONG(src[i]*8388608));
            InterlockedExchange(&m->bus[i],LONG(bus[i]*8388608));
            if(bus[i]>=1)InterlockedOr(&m->clip,1<<i);
            src[i]=bus[i]=0;
        }
        InterlockedExchange(&m->seen,LONG(GetTickCount()));
    }
};
}
