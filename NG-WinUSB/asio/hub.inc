// SPDX-License-Identifier: GPL-3.0-or-later
// Runs only in the demand-started 64-bit engine. No host code or blocking
// calls in the USB packet path. Input and output have the same frame zero.
namespace multi0404 {
struct Reader {
    LONG token=0;
    unsigned start=0, periods=0, missed=0, dropped=0;
    Output next{};
    bool queued=false;
};
struct Sound {
    int32_t parts[clients][2]{};
    int64_t sum[2]{};
};
struct Mixer {
    Objects& o;
    EmusbkEngine& session;
    unsigned run;
    const unsigned tapDelay=tapOffset(routing::measured(48000,block));
    Reader readers[clients]{};
    Sound log[history]{};
    unsigned capturePos=preroll,playPos=0,seq=0,txSeq=0,idle=0,peers=0,clipped=0;
    Input input{};
    Mixer(Objects& obj,EmusbkEngine& e):o(obj),session(e),run(unsigned(o.bus->next())){}
    static int32_t limit(int64_t x){
        return int32_t(std::clamp<int64_t>(x,INT32_MIN,INT32_MAX)) & ~255;
    }
    void publish(){
        bool direct=false;
        peers=0;
        for(unsigned i=0;i<clients;++i){
            auto& p=o.bus->ports[i];
            auto& r=readers[i];
            LONG t=read(p.requested);
            if(t && !(seq%32) && o.owner[i].acquire()){
                InterlockedCompareExchange(&p.requested,0,t);
                o.owner[i].release();t=0;
            }
            if(t!=r.token){
                r=Reader{};
                p.out.discard();
                unsigned n=unsigned(read(p.periods));
                if(t && n && n<=8){
                    r.token=t;r.periods=n;r.start=seq;
                }
            }
            if(r.token){++peers;if(i)direct=true;}
        }
        idle=peers?0:idle+1;
#ifdef EMU_PANEL
        session.multi.peers=peers;
#endif
        if(idle>100 || (!direct && !(seq%4) && o.busy(o.exclusive))){
            SetEvent(session.stop);
            return;
        }
        input.seq=seq;input.run=run;input.packets=unsigned(session.stats.valid);
        input.lost=session.lost.packets;input.feedback=unsigned(session.stats.feedback);
        input.peers=peers;input.clips=clipped;
        for(unsigned i=0;i<clients;++i){
            auto& r=readers[i];
            if(!r.token)continue;
            input.token=r.token;input.late=r.missed;input.drop=r.dropped;
            for(unsigned j=0;j<block;++j){
                const auto& past=log[(seq*block+j-tapDelay)%history];
                for(unsigned c=0;c<2;++c)
                    input.pcm[j][c+2]=limit(past.sum[c]-past.parts[i][c]);
            }
            if(o.bus->ports[i].in.put(input))SetEvent(o.tick[i].value);
            else ++r.dropped;
        }
        ++seq;
    }
    void receive(const unsigned char* data,unsigned frames){
        for(unsigned j=0;j<frames;++j){
            for(unsigned c=0;c<2;++c)input.pcm[capturePos][c]=share0404::unpack(data+6*j+3*c)*256;
            if(++capturePos==block){publish();capturePos=0;}
        }
    }
    void prepareBlock(){
        for(unsigned i=0;i<clients;++i){
            auto& r=readers[i];
            auto& p=o.bus->ports[i];
            if(!r.token || read(p.requested)!=r.token)continue;
            if(int32_t(txSeq-r.start)<int32_t(2*r.periods))continue;
            // Keep at most one future block here. Late data cannot move
            // another client's timeline or become the next block.
            for(unsigned j=0;j<capacity;++j){
                if(!r.queued && !p.out.pop(r.next))break;
                r.queued=r.next.token==r.token && int32_t(r.next.seq-txSeq)>=0;
                if(r.queued)break;
            }
            if(!r.queued || r.next.seq!=txSeq)++r.missed;
        }
    }
    void render(unsigned char* data,unsigned frames){
        for(unsigned j=0;j<frames;++j){
            if(!playPos)prepareBlock();
            auto& frame=log[(txSeq*block+playPos)%history];
            frame=Sound{};
            for(unsigned i=0;i<clients;++i){
                auto& r=readers[i];
                if(!r.token || !r.queued || r.next.seq!=txSeq)continue;
                for(unsigned c=0;c<2;++c){
                    auto x=r.next.pcm[playPos][c]&~255;
                    frame.parts[i][c]=x;
                    frame.sum[c]+=x;
                }
                if(playPos+1==block)r.queued=false;
            }
            for(unsigned c=0;c<2;++c){
                auto total=frame.sum[c];
                auto x=limit(total);
                clipped+=x!=total;
                auto p=data+6*j+3*c;
                p[0]=UCHAR(unsigned(x)>>8);p[1]=UCHAR(unsigned(x)>>16);p[2]=UCHAR(unsigned(x)>>24);
            }
            if(++playPos==block){++txSeq;playPos=0;}
        }
    }
};
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int){
    using namespace multi0404;
    health::View status;status.open();
    try{
        Objects obj;
        if(!obj.leader.acquire())return 0;
        if(obj.busy(obj.exclusive) || !obj.usb.acquire(500))return 2;
        life0404::Watch watch;
        watch.subscribe();
        EmusbkEngine e;e.watch=&watch;
        Handle stop,ready;
        stop.set(CreateEventW(nullptr,TRUE,FALSE,nullptr));
        ready.set(CreateEventW(nullptr,TRUE,FALSE,nullptr));
        e.stop=stop.value;e.ready=ready.value;
        e.stats.hz=48000;
        auto mixer=std::make_unique<Mixer>(obj,e);
        e.driver=mixer.get();
        e.record=[](void* context,unsigned char* data,unsigned long,unsigned frames)->int {
            static_cast<Mixer*>(context)->receive(data,frames);return 0;
        };
        e.play=[](void* context,unsigned char* data,unsigned long,unsigned frames)->int {
            static_cast<Mixer*>(context)->render(data,frames);return 0;
        };
        e.health.open();
        hardware(e);
        SecureZeroMemory(mixer->log,sizeof mixer->log);
        return 0;
    }catch(const std::exception& e){status.event(health::classify(e.what()));return 3;}
    catch(...){status.event(health::transport);return 3;}
}
