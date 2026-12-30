// SPDX-License-Identifier: GPL-3.0-or-later
// Private probe, one OUT at a time. Link only NG's packet and feedback maths.
// Do not use any of the production entry points or its IOCTL backend here.
#include "ng_clock.inc"

static EpState state;
static const ALT_CFG *mode;
static unsigned residual, carry;
static int tracked;
static unsigned pair_phase, pair_step;
static int paired;
int clock_start(unsigned alt) {
    if (alt!=1 && alt!=3 && alt!=5 && alt!=7 && alt!=9 && alt!=10 && alt!=11 && alt!=13 && alt!=15 && alt!=16) return 0;
    mode=FindAlt(1,(UCHAR)alt);
    if (!mode || mode->bNrChannels!=(alt>10?4:2)) return 0;
    EpStateInit(&state,mode);
    paired=!mode->bIntervalIs1ms;
    if(paired){
        // WinUSB schedules one full ms. Accumulate the total in sixteenths
        // for the two high-speed intervals, including both dither corrections.
        pair_phase=0; pair_step=mode->rateHz*16;
        return 1;
    }
    // At 44.1/88.2 kHz NG rounds to whole Q16 units per microframe.
    // Account for the remaining 1.6/3.2 Q16 units per millisecond.
    residual=(unsigned)((unsigned long long)mode->rateHz*65536u-
                        (unsigned long long)state.freqn*8000u);
    if(residual>4000u) return 0;
    carry=0;
    tracked=1;
    return 1;
}
unsigned clock_bytes(void) {
    if(paired){
        unsigned n;
        pair_phase+=pair_step;
        n=pair_phase/16000;
        pair_phase%=16000;
        return n*BytesPerFrame(mode);
    }
    unsigned frames=EpStateNextPacketFrames(&state);
    if(tracked && residual){
        unsigned phase;
        carry+=residual;
        phase=(state.phase&0xffffu)+carry/1000u;
        carry%=1000u;
        frames+=phase>>16;
        state.phase=phase&0xffffu;
    }
    return frames*BytesPerFrame(mode);
}
int clock_feedback(const UCHAR *bytes) {
    unsigned before=state.fb_seen;
    unsigned raw=(unsigned)bytes[0]|((unsigned)bytes[1]<<8)|((unsigned)bytes[2]<<16)|((unsigned)bytes[3]<<24);
    // This 0404 reports 0x002C1900 and 0x00583200 for the fractional rates.
    // Compute the base from integer Hz, not from already-rounded freqn.
    unsigned base=(mode->rateHz/1000u)*65536u+(mode->rateHz%1000u)*64u;
    if(paired){
        int delta;
        base=(mode->rateHz/2000u)*65536u+(mode->rateHz%2000u)*32u;
        delta=(int)raw-(int)base;
        if(delta!=0 && delta!=4096 && delta!=-4096)return 0;
        pair_step=(unsigned)((int)mode->rateHz*16+delta/4096*2000);
        return 1;
    }
    EpStateHandleFb(&state,bytes,4);
    if(state.fb_seen==before || state.fb_invalid) return 0;
    tracked=raw==base || raw==base+4096u || raw==base-4096u;
    if(tracked){
        state.freqm=state.freqn;
        if(raw>base) state.freqm+=512;
        if(raw<base) state.freqm-=512;
    }
    return 1;
}
