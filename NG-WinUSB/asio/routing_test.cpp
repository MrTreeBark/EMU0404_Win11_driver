// SPDX-License-Identifier: GPL-3.0-or-later
#include "panel_config.h"
#include <cstdio>
int main(){
    using namespace routing;
    constexpr int32_t x[]={INT32_MIN,INT32_MAX-255,-512,512, 0,256,512,768,
        INT32_MIN,INT32_MIN,INT32_MIN,INT32_MIN, INT32_MAX-255,INT32_MAX-255,INT32_MAX-255,INT32_MAX-255};
    for(unsigned mask=0;mask<16;mask++){
        float y[4]{},unity[]={1,1,1,1};
        auto peak=convert(x,y,4,mask,unity,unity);
        if(mask==15 && peak!=4.f)return 9;
        for(unsigned j=0;j<4;j++){
            long long total=0;
            for(unsigned k=0;k<4;k++)if((mask>>k)&1)total+=x[j*4+k]/256;
            if(y[j]!=float(total/8388608.))return 1;
        }
    }
    for(unsigned bits=0;bits<65536;bits++){
        auto c=forApp(bits|(1<<18),L"Audacity4.exe");
        for(unsigned i=0;i<4;i++)if(c.row(i)!=((bits>>(4*i))&15))return 2;
    }
    if(forApp(0xffffffff,L"Audacity4.exe").word!=defaults ||
       forApp(0x3fffff,L"voicemeeter8.exe").word!=defaults ||
       forApp(0x3fffff,L"emu_windows.exe").word!=defaults ||
       forApp(0,L"other.exe").word!=defaults || forApp(0,L"Audacity4.exe").hz()!=44100 ||
       forApp(0x3fffff,L"DAW.exe").buffer()!=1024)return 3;
    const int32_t source[4]={0,0,0x40000000,0x70000000};
    float unity[]={1,1,1,1},half[]={1,1,.5f,.5f},result=0;
    if(convert(source,&result,1,7,unity,unity)!=.5f||result!=.5f)return 4;
    if(convert(source,&result,1,11,unity,unity)!=.875f||result!=.875f)return 5;
    if(convert(source,&result,1,7,half,half)!=.25f||result!=.25f)return 6;
    puts("PASS 65536 matrices, 16 float sums, +12.04 dBFS intact, A+B+L/R with quiet A/B unity, -6.02 dB trim, host scope");
    return 0;
}
