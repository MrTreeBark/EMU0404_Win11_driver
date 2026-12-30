// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <windows.h>
#include <cfgmgr32.h>
#include <cfg.h>
#include <string>
#include <vector>
#include <cwchar>
#include <stdexcept>
namespace emu0404 {
inline constexpr wchar_t function[]=L"USB\\VID_041E&PID_3F04&MI_00";
inline constexpr wchar_t composite[]=L"USB\\VID_041E&PID_3F04";
inline constexpr GUID interfaceId={0x57493c49,0xfeed,0x4b6e,{0x8e,0xf4,0xf4,0xc1,0xbd,0xa1,0x88,0xeb}};
inline bool instance(const wchar_t* name,const wchar_t* model){
    const auto n=wcslen(model);
    return !_wcsnicmp(name,model,n) && name[n]==L'\\' && name[n+1] && !wcschr(name+n+1,L'\\');
}
inline void requireNode(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
struct Info {
    std::wstring id,parent,service;
    DEVINST node=0;
    ULONG problem=0,flags=0;
};
inline std::wstring service(DEVINST node){
    wchar_t text[256]{};
    ULONG bytes=sizeof(text),type=0;
    auto r=CM_Get_DevNode_Registry_PropertyW(node,CM_DRP_SERVICE,&type,text,&bytes,0);
    if(r==CR_NO_SUCH_VALUE)return {};
    requireNode(r==CR_SUCCESS && type==REG_SZ && bytes<sizeof(text),"Cannot validate USB service");
    return text;
}
inline Info find(){
    Info v;
    constexpr ULONG filter=CM_GETIDLIST_FILTER_ENUMERATOR|CM_GETIDLIST_FILTER_PRESENT;
    std::vector<wchar_t> list;
    for(int tries=0;;tries++){
        ULONG n=0;
        requireNode(CM_Get_Device_ID_List_SizeW(&n,L"USB",filter)==CR_SUCCESS,"USB enumeration size");
        list.assign(n+2,0);
        auto r=CM_Get_Device_ID_ListW(L"USB",list.data(),n,filter);
        if(tries<3 && r==CR_BUFFER_SMALL)continue;
        requireNode(r==CR_SUCCESS,"USB enumeration");break;
    }
    for(auto p=list.data();*p;p+=wcslen(p)+1){
        if(!instance(p,function))continue;
        requireNode(v.id.empty(),"Multiple E-MU 0404 functions. Disconnect the other unit.");
        v.id=p;
    }
    requireNode(!v.id.empty(),"No present 0404 MI_00");
    requireNode(CM_Locate_DevNodeW(&v.node,v.id.data(),CM_LOCATE_DEVNODE_NORMAL)==CR_SUCCESS,"Locate MI_00");
    DEVINST top=0;wchar_t id[MAX_DEVICE_ID_LEN]{};
    requireNode(CM_Get_Parent(&top,v.node,0)==CR_SUCCESS && CM_Get_Device_IDW(top,id,MAX_DEVICE_ID_LEN,0)==CR_SUCCESS &&
                instance(id,composite) && !_wcsicmp(service(top).c_str(),L"usbccgp"),"Unexpected composite parent");
    v.parent=id;
    ULONG flags=0,problem=0;
    requireNode(CM_Get_DevNode_Status(&flags,&problem,top,0)==CR_SUCCESS && !problem &&
        (flags&DN_STARTED) && !(flags&DN_HAS_PROBLEM),"Composite parent is not ready");
    wchar_t ids[1024]{};ULONG size=sizeof(ids)-4,type=0;
    requireNode(CM_Get_DevNode_Registry_PropertyW(v.node,CM_DRP_HARDWAREID,&type,ids,&size,0)==CR_SUCCESS &&
                type==REG_MULTI_SZ,"MI_00 hardware ID unavailable");
    bool found=false;
    for(auto p=ids;*p;p+=wcslen(p)+1)if(!_wcsicmp(p,function))found=true;
    requireNode(found,"Unexpected MI_00 hardware ID");
    requireNode(CM_Get_DevNode_Status(&v.flags,&v.problem,v.node,0)==CR_SUCCESS,"MI_00 status");
    v.service=service(v.node);
    return v;
}
inline std::wstring path(const GUID& guid,std::wstring* identity=nullptr){
    auto v=find();
    requireNode(!v.problem && (v.flags&DN_STARTED) && !(v.flags&DN_HAS_PROBLEM),"MI_00 PnP problem");
    requireNode(!_wcsicmp(v.service.c_str(),L"WinUSB"),"MI_00 requires WinUSB");
    if(identity && !identity->empty())requireNode(!_wcsicmp(identity->c_str(),v.parent.c_str()),"Different 0404. Reopen this stream to select it.");
    for(unsigned tries=0;;++tries){
        ULONG n=0;
        requireNode(CM_Get_Device_Interface_List_SizeW(&n,const_cast<GUID*>(&guid),v.id.data(),CM_GET_DEVICE_INTERFACE_LIST_PRESENT)==CR_SUCCESS,"MI_00 path size");
        std::vector<wchar_t> paths(n+2);
        auto rc=CM_Get_Device_Interface_ListW(const_cast<GUID*>(&guid),v.id.data(),paths.data(),n,CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
        if(rc==CR_BUFFER_SMALL && tries<3)continue;
        requireNode(rc==CR_SUCCESS && paths[0] && !paths[wcslen(paths.data())+1],"Expected one published 0404 interface");
        if(identity)*identity=v.parent;
        return paths.data();
    }
}
}
