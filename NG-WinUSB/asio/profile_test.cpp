// SPDX-License-Identifier: GPL-3.0-or-later
// Offline ASIO capability audit. No device, COM registration or audio delivery.
#include "emusbk_asio.h"
#include "session.h"
#include <cstdio>
#include <initializer_list>

static EmuAsioDriver* active;
static unsigned framesNow, calls, mismatched;
static void checkPosition(long,ASIOBool){
    ASIOSamples p{};ASIOTimeStamp t{};
    unsigned expected=framesNow*calls+(calls?7936u:0u);
    if(active->getSamplePosition(&p,&t)!=ASE_OK || p.hi || p.lo!=expected)++mismatched;
    ++calls;
}
bool EmusbkEngine::present(char*) { return true; }
DWORD WINAPI EmusbkEngine::run(void* context) {
    auto& e = *static_cast<EmusbkEngine*>(context);
    InterlockedExchange(&e.clockSource,1);
    if(e.blockIO){
        // 62 missing 128-frame blocks, about 165 ms. No second padding step.
        int32_t in[4*1024]{},out[2*1024]{};
        e.blockIO(e.driver,in,out);e.skipFrames=7936;
        e.blockIO(e.driver,in,out);e.blockIO(e.driver,in,out);
    }
    SetEvent(e.ready);
    WaitForSingleObject(e.stop, 5000);
    return 0;
}


int main() {
    unsigned mismatches = 0, trials = 0;
    puts("bits,hz,frames,reported_in,requested_in,requested_out,can_rate,set_rate,buffers,start,message");
    for (long hz : {44100L, 48000L, 88200L, 96000L, 176400L, 192000L})
    for (long frames : {128L, 256L, 512L, 1024L})
    for (bool all : {false, true}) {
        EmuAsioDriver driver;
        long inputs = 0, outputs = 0;
        if (!driver.init(nullptr) || driver.getChannels(&inputs, &outputs) != ASE_OK ||
            inputs < 2 || inputs > 4 || outputs != (digitalDriver?4:2)) return 2;
        const long requested = all ? inputs : 2;
        ASIOBufferInfo info[8]{};
        for (long i = 0; i < requested + outputs; ++i) {
            info[i].isInput = i < requested;
            info[i].channelNum = i < requested ? i : i - requested;
        }
        if constexpr(digitalDriver){
            for(int side=0;side<2;side++)for(long c=0;c<=4;c++){
                ASIOChannelInfo ci{}; ci.isInput=side;ci.channel=c;
                const auto result=driver.getChannelInfo(&ci);
                if(c==4){if(result!=ASE_InvalidParameter)return 10;}
                else if(result!=ASE_OK || ci.type!=ASIOSTInt32LSB || ci.channelGroup!=c/2 || (c>=2&&!strstr(ci.name,"S/PDIF")))return 11;
            }
        }
        active=&driver;framesNow=unsigned(frames);calls=0;
        ASIOCallbacks cb{checkPosition, nullptr, nullptr, nullptr};
        const auto can = driver.canSampleRate(hz);
        const auto set = driver.setSampleRate(hz);
        if(inputs!=(studioDriver&&!digitalDriver?2:4))return 3;
        if(digitalDriver ? hz>96000 : (!studioDriver && hz!=48000)){
            if(can!=ASE_NoClock || set!=ASE_NoClock)return 6;
            continue;
        }
        if(can!=ASE_OK || set!=ASE_OK)return 3;
        const auto buffers = driver.createBuffers(info, requested + outputs, frames, &cb);
        if (buffers != ASE_OK) return 4;
        long lin=0,lout=0;
        if(driver.getLatencies(&lin,&lout)!=ASE_OK || lin<=0 || lout<=0)return 8;
        long expected=routing::measured(unsigned(hz),unsigned(frames));
        if constexpr(!digitalDriver) if(routing::load().compensate() && expected && lin+lout!=expected)return 9;
        const auto start = driver.start();
        char reason[128]{};
        if (start != ASE_OK) driver.getErrorMessage(reason);
        printf("%u,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%s\n",
               unsigned(sizeof(void*) * 8), hz, frames, inputs, requested, outputs,
               long(can), long(set), long(buffers), long(start), reason);
        ASIOClockSource source{};long count=1;
        if(driver.getClockSources(&source,&count)!=ASE_OK || count!=1 ||
           strcmp(source.name,"External S/PDIF")!=0)return 13;
        ++trials;
        if (start != ASE_OK) ++mismatches;
        if (driver.stop() != ASE_OK || driver.disposeBuffers() != ASE_OK) return 5;
        if constexpr(!digitalDriver) if(hz==48000 && calls!=3)return 7;
    }
    fprintf(stderr, "%u of %u starts refused after successful negotiation\n", mismatches, trials);
    return mismatches || mismatched ? 1 : 0;
}
