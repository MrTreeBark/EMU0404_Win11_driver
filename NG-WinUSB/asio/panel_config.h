// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "install_path.h"
#include <windows.h>
#include <cstdint>
#include <cwchar>
#include <string>
#include <cmath>
#include <cstring>
#pragma comment(lib,"advapi32.lib")

namespace routing {
constexpr unsigned studio=0x8421; // 4 rows (inputs presented to the host), bits A B L R
constexpr unsigned defaults=studio|(1u<<18);
constexpr unsigned rates[]={44100,48000,88200,96000,176400,192000};
struct Config {
    unsigned word=defaults;
    bool enabled=false, audacity=false;
    float gain[4]{1,1,1,1};
    unsigned startIndex=1;
    unsigned hz()const{return rates[startIndex<6?startIndex:1];}
    unsigned buffer()const{return 128u<<((word>>16)&3);}
    unsigned row(unsigned n)const{return (word>>(4*n))&15;}
    bool compensate()const{return (word&(1u<<20))!=0;}
    bool global()const{return (word&(1u<<21))!=0;}
};
inline Config forApp(unsigned value,const wchar_t* exe){
    if(value>0x3fffff || !_wcsnicmp(exe,L"voicemeeter",11) ||
       !_wcsicmp(exe,L"emu_windows.exe"))return {};
    Config candidate{value};
    candidate.startIndex=(value>>18)&3;
    candidate.audacity=!_wcsicmp(exe,L"Audacity4.exe") || !_wcsicmp(exe,L"audacity.exe");
    candidate.enabled=candidate.global()||candidate.audacity;
    if(candidate.enabled)return candidate;
    return {};
}
inline Config load(bool panel=false){
    wchar_t file[MAX_PATH]{};
    auto n=GetModuleFileNameW(nullptr,file,MAX_PATH);
    if(!n || n>=MAX_PATH)return {};
    const auto slash=wcsrchr(file,L'\\');
    constexpr auto path=L"Software\\EMU0404NG\\Panel";
    DWORD data=defaults,length=sizeof data;
    int32_t saved[5]{};DWORD bytes=sizeof saved;
    if(RegGetValueW(HKEY_CURRENT_USER,path,L"SettingsV6",RRF_RT_REG_BINARY,nullptr,saved,&bytes)==ERROR_SUCCESS &&
       bytes==sizeof saved && unsigned(saved[0])<=0x3fffff)data=unsigned(saved[0]);
    else {
        memset(saved,0,sizeof saved);
        if(RegGetValueW(HKEY_CURRENT_USER,path,L"SettingsV5",RRF_RT_REG_DWORD,nullptr,&data,&length)!=ERROR_SUCCESS)data=defaults;
    }
    auto cfg=forApp(data,panel?L"Audacity4.exe":(slash?slash+1:file));
#ifdef EMU_STUDIO
    cfg={};cfg.word=(data&0x130000)|defaults;
    DWORD index=0,len=4;
    cfg.startIndex=(RegGetValueW(HKEY_CURRENT_USER,path,L"StudioRate",RRF_RT_REG_DWORD,nullptr,&index,&len)==ERROR_SUCCESS && index<6)?index:((data>>18)&3);
#else
    cfg.startIndex=1;
#endif
    if(cfg.enabled)for(int j=0;j<4;++j){
        const auto db=saved[j+1];
        if(db<-600)cfg.gain[j]=0;
        else if(db>=-600 && db<=240)cfg.gain[j]=std::pow(10.f,float(db)/200.f);
    }
    return cfg;
}
inline long measured(unsigned rate,unsigned block){
    wchar_t key[64]{};
    swprintf_s(key,L"Loop64_%u_%u",rate,block);
    DWORD result=0,len=4;
    if(RegGetValueW(HKEY_CURRENT_USER,L"Software\\EMU0404NG\\Panel",key,RRF_RT_REG_DWORD,nullptr,&result,&len)==ERROR_SUCCESS
        && result>=2*block && result<=rate/4)return long(result);
    return 0;
}
inline const char* title(unsigned mask){
    static constexpr const char* names[]={"Mute","Input A","Input B","A + B","Backing L","A + L","B + L","A + B + L",
        "Backing R","A + R","B + R","A + B + R","L + R","A + L + R","B + L + R","A + B + L + R"};
    return names[mask&15];
}
// Input sums stay in floating point through ASIO. No normalizer, saturation or compressor.
inline float convert(const int32_t* src,void* target,unsigned frames,unsigned mask,
                     const float* before,const float* after){
    unsigned lanes[4]{},count=0;
    for(unsigned i=0;i<4;i++)if(mask&(1u<<i))lanes[count++]=i;
    float peak=0;
    for(unsigned j=0;j<frames;j++){
        double total=0;
        for(unsigned k=0;k<count;k++){
            const auto c=lanes[k];
            const double level=before[c]+(after[c]-before[c])*double(j+1)/frames;
            total+=src[j*4+c]*level;
        }
        float value=float(total/2147483648.);
        memcpy(static_cast<unsigned char*>(target)+j*4,&value,sizeof value);
        if(std::abs(value)>peak)peak=std::abs(value);
    }
    return peak;
}
inline bool launch(){
    HMODULE mod=nullptr;
    static const wchar_t anchor[]=L"0404 panel";
    wchar_t path[MAX_PATH]{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             anchor,&mod))return false;
    auto n=GetModuleFileNameW(mod,path,MAX_PATH);
    if(!n || n>=MAX_PATH)return false;
    const auto dir=location0404::tools(path);
    auto file=dir+L"\\EMU0404Panel.exe";
    STARTUPINFOW si{};si.cb=sizeof si;
    PROCESS_INFORMATION pi{};
    if(!CreateProcessW(file.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,dir.c_str(),&si,&pi))return false;
    CloseHandle(pi.hProcess);CloseHandle(pi.hThread);
    return true;
}
}
