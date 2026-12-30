// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <windows.h>
#include <cstdint>
// Separate identity from upstream SYS ASIO, Creative, ASIO4ALL and the PnP GUID.
#ifdef EMU_DIGITAL
inline constexpr bool digitalDriver=true;
#else
inline constexpr bool digitalDriver=false;
#endif
#ifdef EMU_DIGITAL
inline constexpr GUID usbAsioId={0x2901e3ba,0x4ec1,0x49f7,{0xbf,0xf7,0xc8,0x57,0x56,0xbe,0x8f,0xa9}};
inline constexpr bool studioDriver=true;
#elif defined(EMU_STUDIO)
inline constexpr GUID usbAsioId={0x8a32eab5,0xa54a,0x45c0,{0x8d,0x42,0x4d,0x6a,0x76,0xe3,0x68,0x9b}};
inline constexpr bool studioDriver=true;
#else
inline constexpr bool studioDriver=false;
inline constexpr GUID usbAsioId={0x1d785239,0x8901,0x46cf,{0x8f,0xa9,0xc7,0x36,0xc1,0x2c,0x4b,0x2f}};
#endif
inline bool shareable0404(unsigned rateHz){return !digitalDriver && rateHz==48000;}
inline constexpr long statsSelector=0x57425553;
inline constexpr long zeroFeedbackSelector=0x57425554;
inline constexpr long packetLossSelector=0x57425555;
inline constexpr long bridgeSelector=0x57425556, shareStatsSelector=0x57425557;
inline constexpr long multiSelector=0x57425558;
struct MultiStats { unsigned run=0, first=0, last=0, peers=0; };
struct ShareStats {
    uint64_t sent=0, received=0, drop=0, starve=0, clipped=0, handoffs=0;
};
struct PacketLoss { unsigned packets=0, frames=0; };
inline constexpr unsigned settle=64;
#ifdef EMU_QUEUE_MS
inline constexpr unsigned depth=EMU_QUEUE_MS, preferredFrames=128, fifoMs=1;
#else
inline constexpr unsigned depth=8, preferredFrames=256, fifoMs=2;
#endif
struct RunStats {
    unsigned size=sizeof(RunStats);
    unsigned hz=0, feedbackGap=0, rateRead=0, restored=0;
    uint64_t intervals=0, valid=0, feedback=0, startupErrors=0, stale=0, abnormalStart=0;
    uint64_t received=0, sent=0, nonzeroOut=0, switches=0, missing=0, overruns=0;
    uint64_t returnValid=0, returnOdd=0, returnErrors=0, returnStale=0, returnFeedback=0;
};
