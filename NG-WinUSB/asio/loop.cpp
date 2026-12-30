// SPDX-License-Identifier: GPL-3.0-or-later
// Runs only on explicit request. No monitoring, recording to disk or mixer changes.
#define wmain general_test_main
#include "host.cpp"
#undef wmain
#include <algorithm>
#include <vector>
namespace measure {
constexpr int repeats=4;
struct Trial {
    ASIOBufferInfo io[4]={{1,0,{}},{1,1,{}},{0,0,{}},{0,1,{}}};
    int hz=0,block=0,n=0,pos=0,first=0,spacing=0,limit=0;
    std::atomic<bool> done{false};
    std::vector<float> input,marker;
    void prepare(int rate,int frames){
        hz=rate;block=frames;pos=0;n=rate/100;
        first=hz/5;spacing=hz/6;limit=first+spacing*repeats;
        input.assign(limit,0);marker.resize(n);done=false;
        constexpr double pi=3.141592653589793;
        for(int i=0;i<n;++i){
            const double t=double(i)/hz,w=sin(pi*i/(n-1));
            const double amp=.015*w*w*sin(2*pi*(630*t+.5*(hz>=88200?15500:7700)*hz/n*t*t));
            marker[i]=float(hz>96000?std::round(amp*128)/128:amp);
        }
    }
    void process(long b){
        auto a=static_cast<int32_t*>(io[0].buffers[b]);
        auto l=static_cast<int32_t*>(io[2].buffers[b]);
        auto r=static_cast<int32_t*>(io[3].buffers[b]);
        for(int i=0;i<block;i++){
            int32_t x=0;
            if(pos<limit){
                input[pos]=float(a[i]/2147483648.);
                if(pos>=first && (pos-first)%spacing<n)
                    x=int32_t(marker[(pos-first)%spacing]*2147483648.);
                ++pos;
            }
            l[i]=x;r[i]=0;
        }
        if(pos>=limit)done=true;
    }
    // Normalized correlation. Reject noise, inconsistent returns and clipping.
    int result(){
        double norm=0;for(auto v:marker)norm+=v*v;
        bool valid=true;int delays[repeats]{};
        for(int k=0;k<repeats;k++){
            const int origin=first+spacing*k;
            const int span=2*block+hz/20;
            double best=0;int idx=-1;
            for(int j=0;j<span+n;j++)if(std::abs(input[origin+j])>.995)return 0;
            for(int d=2*block;d<span;d++){
                double xy=0,xx=0;
                for(int i=0;i<n;i++){
                    double x=input[origin+d+i];xx+=x*x;xy+=x*marker[i];
                }
                if(xx<1e-10*n)continue;
                double score=std::abs(xy)/sqrt(norm*xx);
                if(score>best){best=score;idx=d;}
            }
            printf("pulse=%d samples=%d correlation=%.5f\n",k+1,idx,best);
            if(best<.85 || idx<0)valid=false;
            delays[k]=idx;
        }
        std::sort(delays,delays+repeats);
        if(!valid || delays[repeats-1]-delays[0]>1)return 0;
        return delays[repeats/2];
    }
    ~Trial(){if(!input.empty())SecureZeroMemory(input.data(),input.size()*sizeof(float));}
};
static Trial trial;
void process(long idx,ASIOBool){trial.process(idx);}
}
int wmain(int argc,wchar_t** argv){
    using namespace measure;
    try{
        if(argc==2 && !wcscmp(argv[1],L"--self-test")){
            trial.prepare(48000,1024);
            check(!trial.result(),"noise rejection");
            for(int k=0;k<repeats;k++)for(int j=0;j<trial.n;j++)
                trial.input[trial.first+k*trial.spacing+2503+j]=-.05f*trial.marker[j];
            check(trial.result()==2503,"known offset");
            trial.input[trial.first+2900]=1;
            check(!trial.result(),"clipping rejection");
            return 0;
        }
        check(argc==4 && !wcscmp(argv[1],L"--loop-L-A"),"explicit loopback required");
        int rate=_wtoi(argv[2]),frames=_wtoi(argv[3]);
        check(frames>=128 && frames<=1024 && !(frames&(frames-1)),"buffer");
        Library lib;lib.open();auto d=lib.asio;
        check(d->init(nullptr) && d->canSampleRate(rate)==ASE_OK,"rate or device");
        reportError(d,"rate",d->setSampleRate(rate));
        trial.prepare(rate,frames);
        ASIOCallbacks cb{process,nullptr,nullptr,nullptr};
        reportError(d,"buffers",d->createBuffers(trial.io,4,frames,&cb));
        long il=0,ol=0;d->getLatencies(&il,&ol);
        reportError(d,"start",d->start());
        auto until=GetTickCount64()+3200;
        while(!trial.done && GetTickCount64()<until)Sleep(5);
        reportError(d,"stop",d->stop());
        RunStats stats{};PacketLoss losses{};ShareStats stream{};
        check(d->future(statsSelector,&stats)==ASE_SUCCESS && d->future(packetLossSelector,&losses)==ASE_SUCCESS &&
              d->future(shareStatsSelector,&stream)==ASE_SUCCESS,"read counters");
        reportError(d,"close",d->disposeBuffers());
        lib.close();
        check(trial.done && !losses.packets && !stats.overruns && !stats.missing &&
              !stream.starve && !stream.drop && !stream.handoffs,"unstable stream");
        double peak=0;
        for(auto v:trial.input)peak=(std::max)(peak,std::abs(double(v)));
        printf("input_peak=%.7f rx=%llu tx=%llu feedback=%llu gap=%u startup=%llu\n",peak,stats.received,stats.sent,stats.feedback,stats.feedbackGap,stats.abnormalStart);
        int delay=trial.result();check(delay>0,"no stable cable signal");
        printf("MEASURED %d %d %d reported=%ld+%ld\n",rate,frames,delay,il,ol);
        return 0;
    }catch(const std::exception& e){fprintf(stderr,"FAIL %s\n",e.what());return 2;}
}
