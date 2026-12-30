// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace desk {
// Public meter order is analog input L/R, analog output L/R, then S/PDIF
// input L/R and output L/R. A partial trailing frame is never sampled.
inline void scanPeaks(unsigned (&levels)[8],const unsigned char* pcm,unsigned bytes,unsigned stride,unsigned offset){
    if((stride!=6 && stride!=12) || offset>2)return;
    for(unsigned f=0;f<bytes/stride;f++){
        for(unsigned lane=0;lane<stride/3;lane++){
            const auto* src=pcm+f*stride+3*lane;
            const auto slot=offset+(lane&1)+(lane>=2?4:0);
            const unsigned v=src[0]|(unsigned(src[1])<<8)|(unsigned(src[2])<<16);
            const unsigned peak=v&0x800000?0x1000000-v:v;
            if(peak>levels[slot])levels[slot]=peak;
        }
    }
}
}
