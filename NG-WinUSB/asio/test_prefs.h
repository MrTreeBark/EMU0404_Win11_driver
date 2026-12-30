// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
struct TestPreferences {
    HKEY temp=nullptr,settings=nullptr;
    std::wstring name;
    void open(){
        GUID id{};wchar_t text[64]{};
        check(CoCreateGuid(&id)==S_OK && StringFromGUID2(id,text,64)>0,"test id");
        name=L"Software\\Emu0404Check-"+std::wstring(text);
        DWORD created=0;
        check(RegCreateKeyExW(HKEY_CURRENT_USER,name.c_str(),0,nullptr,REG_OPTION_VOLATILE,KEY_ALL_ACCESS,
                             nullptr,&temp,&created)==0 && created==REG_CREATED_NEW_KEY,"temporary preferences");
        check(RegCreateKeyExW(temp,L"Software\\EMU0404NG\\Panel",0,nullptr,REG_OPTION_VOLATILE,KEY_ALL_ACCESS,
                            nullptr,&settings,nullptr)==0,"test settings");
        check(RegOverridePredefKey(HKEY_CURRENT_USER,temp)==0,"isolate settings");
    }
    void set(DWORD v){
        check(RegSetValueExW(settings,L"SettingsV5",0,REG_DWORD,(BYTE*)&v,sizeof v)==0,"write test");
    }
    ~TestPreferences(){
        if(temp){
            RegOverridePredefKey(HKEY_CURRENT_USER,nullptr);
            if(settings)RegCloseKey(settings);
            RegCloseKey(temp);
            RegDeleteTreeW(HKEY_CURRENT_USER,name.c_str());
        }
    }
};
