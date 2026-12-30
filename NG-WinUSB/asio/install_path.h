// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <windows.h>
#include <string>
#include <cwchar>
#pragma comment(lib,"advapi32.lib")
namespace location0404 {
inline bool registered(wchar_t (&value)[MAX_PATH],bool studio,bool native,bool digital=false){
    const auto key=digital?LR"(SOFTWARE\Classes\CLSID\{2901e3ba-4ec1-49f7-bff7-c85756be8fa9}\InprocServer32)":
                   studio?LR"(SOFTWARE\Classes\CLSID\{8a32eab5-a54a-45c0-8d42-4d6a76e3689b}\InprocServer32)":
                          LR"(SOFTWARE\Classes\CLSID\{1d785239-8901-46cf-8fa9-c736c12c4b2f}\InprocServer32)";
    DWORD bytes=sizeof value;
    return RegGetValueW(HKEY_LOCAL_MACHINE,key,L"",RRF_RT_REG_SZ|
              (native?RRF_SUBKEY_WOW6464KEY:RRF_SUBKEY_WOW6432KEY),nullptr,value,&bytes)==ERROR_SUCCESS &&
           bytes>sizeof(wchar_t) && bytes<=sizeof value && value[1]==L':' && value[2]==L'\\';
}
inline std::wstring tools(const wchar_t* dll){
    std::wstring dir(dll);
#ifndef _WIN64
    // Follow the installed native ASIO peer only for a registered 32-bit module.
    // Unregistered test builds must never start a system copy.
    wchar_t current[MAX_PATH]{},native[MAX_PATH]{};
    const auto* part=wcsrchr(dll,L'\\');
    const bool studio=part && !_wcsicmp(part+1,L"emu0404_studio.dll");
    const bool digital=part && !_wcsicmp(part+1,L"emu0404_digital.dll");
    if(registered(current,studio,false,digital) && !_wcsicmp(dll,current) && registered(native,studio,true,digital)){
        const auto* peer=wcsrchr(native,L'\\');
        if(peer && part && !_wcsicmp(peer,part))dir=native;
    }
#endif
    dir.resize(dir.find_last_of(L'\\'));
    return dir;
}
}
