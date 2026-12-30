// Select only the currently verified composite function, never the USB parent.
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <setupapi.h>
#include <newdev.h>
#include <cfgmgr32.h>
#include <cfg.h>
#include <cstdio>
#include <vector>
#include <string>

#include "device_0404.h"
namespace {
const wchar_t* id=nullptr;
const wchar_t* parent=nullptr;
struct Devices {
    HDEVINFO h=SetupDiCreateDeviceInfoList(nullptr,nullptr);
    ~Devices(){if(h!=INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(h);}
};
void ensure(bool ok,const char* op){
    if(!ok){fprintf(stderr,"Guard: %s\n",op);throw 1;}
}
void check(BOOL ok,const char* op){
    if(!ok){
        const auto err=GetLastError();
        fprintf(stderr,"%s Win32=0x%08lx (%lu)\n",op,err,err);
        throw 1;
    }
}
void verify(const SP_DEVINFO_DATA& node,bool undo){
    auto current=emu0404::find();
    ensure(current.node==node.DevInst && !_wcsicmp(current.id.c_str(),id) && !_wcsicmp(current.parent.c_str(),parent),"MI_00 changed");
    DEVINST p=0;
    wchar_t name[MAX_DEVICE_ID_LEN]={};
    ensure(CM_Get_Parent(&p,node.DevInst,0)==CR_SUCCESS &&
           CM_Get_Device_IDW(p,name,MAX_DEVICE_ID_LEN,0)==CR_SUCCESS &&
           !_wcsicmp(name,parent),"parent");
    ULONG flags=0,problem=0;
    ensure(CM_Get_DevNode_Status(&flags,&problem,node.DevInst,0)==CR_SUCCESS,"node status");
    wchar_t service[128]={};
    ULONG sz=sizeof(service),type=0;
    auto rc=CM_Get_DevNode_Registry_PropertyW(node.DevInst,CM_DRP_SERVICE,&type,service,&sz,0);
    if(undo){
        ensure(rc==CR_SUCCESS && type==REG_SZ && !_wcsicmp(service,L"WinUSB"),"undo only bound WinUSB");
    }else{
        ensure(problem==CM_PROB_FAILED_INSTALL && !(flags&DN_STARTED),"expected Code 28");
        ensure(rc==CR_NO_SUCH_VALUE || (rc==CR_SUCCESS && !service[0]),"unexpected service");
    }
    const auto key=std::wstring(L"SYSTEM\\CurrentControlSet\\Enum\\")+id+L"\\Device Parameters";
    for(auto val:{L"DeviceInterfaceGUIDs",L"DeviceInterfaceGUID"}){
        DWORD length=0;
        ensure(RegGetValueW(HKEY_LOCAL_MACHINE,key.c_str(),val,RRF_RT_ANY,nullptr,nullptr,&length)==ERROR_FILE_NOT_FOUND,
               "interface GUID already present; use the orchestration script");
    }
}
SP_DRVINFO_DATA_W candidate(HDEVINFO h,SP_DEVINFO_DATA& node){
    wchar_t win[MAX_PATH]={};
    auto n=GetWindowsDirectoryW(win,MAX_PATH);
    ensure(n>0 && n<MAX_PATH,"Windows folder");
    auto inf=std::wstring(win)+L"\\INF\\winusb.inf";
    SP_DEVINSTALL_PARAMS_W params={};params.cbSize=sizeof(params);
    check(SetupDiGetDeviceInstallParamsW(h,&node,&params),"read list flags");
    params.Flags |= DI_ENUMSINGLEINF | DI_QUIETINSTALL;
    params.FlagsEx |= DI_FLAGSEX_ALLOWEXCLUDEDDRVS;
    ensure(!wcscpy_s(params.DriverPath,inf.c_str()),"INF path");
    check(SetupDiSetDeviceInstallParamsW(h,&node,&params),"set list flags");
    check(SetupDiBuildDriverInfoList(h,&node,SPDIT_CLASSDRIVER),"build list");
    SP_DRVINFO_DATA_W chosen={};
    unsigned count=0;
    for(DWORD i=0;;++i){
        SP_DRVINFO_DATA_W drv={};drv.cbSize=sizeof(drv);
        if(!SetupDiEnumDriverInfoW(h,&node,SPDIT_CLASSDRIVER,i,&drv)){
            ensure(GetLastError()==ERROR_NO_MORE_ITEMS,"enumerate list");break;
        }
        DWORD bytes=0;
        if(!SetupDiGetDriverInfoDetailW(h,&node,&drv,nullptr,0,&bytes))
            ensure(GetLastError()==ERROR_INSUFFICIENT_BUFFER,"size details");
        std::vector<BYTE> buffer(bytes+sizeof(SP_DRVINFO_DETAIL_DATA_W));
        auto detail=reinterpret_cast<SP_DRVINFO_DETAIL_DATA_W*>(buffer.data());
        detail->cbSize=sizeof(*detail);
        check(SetupDiGetDriverInfoDetailW(h,&node,&drv,detail,static_cast<DWORD>(buffer.size()),nullptr),"details");
        if(_wcsicmp(detail->HardwareID,L"USB\\MS_COMP_WINUSB") ||
           _wcsicmp(detail->SectionName,L"WINUSB") ||
           _wcsicmp(drv.ProviderName,L"Microsoft") ||
           _wcsicmp(detail->InfFileName,inf.c_str()))continue;
        SP_DRVINSTALL_PARAMS dp={};dp.cbSize=sizeof(dp);
        check(SetupDiGetDriverInstallParamsW(h,&node,&drv,&dp),"candidate flags");
        const DWORD good=DNF_INBOX_DRIVER|DNF_INF_IS_SIGNED;
        const DWORD bad=DNF_BAD_DRIVER|DNF_EXCLUDEFROMLIST|DNF_ALWAYSEXCLUDEFROMLIST;
        ensure((dp.Flags&good)==good && !(dp.Flags&bad),"signed inbox candidate");
        ++count; chosen=drv;
        wprintf(L"%ls | %ls | %ls | %ls flags=%08lx\n",drv.ProviderName,detail->InfFileName,
                detail->SectionName,detail->HardwareID,dp.Flags);
    }
    ensure(count==1,"unique generic Microsoft driver");
    return chosen;
}
}
int wmain(int argc,wchar_t** argv){
    try {
        auto found=emu0404::find();
        id=found.id.c_str();parent=found.parent.c_str();
        if(argc==2 && !wcscmp(argv[1],L"--status")){
            if(found.problem==28 && found.service.empty()){puts("Unbound");return 0;}
            emu0404::path(emu0404::interfaceId);
            puts("Ready");return 0;
        }
        ensure(argc==4 && !_wcsicmp(argv[2],id) && !_wcsicmp(argv[3],parent),"exact MI_00 and composite IDs required");
        const bool undo=!wcscmp(argv[1],L"--unbind");
        const bool apply=!wcscmp(argv[1],L"--bind");
        ensure(undo || apply || !wcscmp(argv[1],L"--plan"),"expected --plan, --bind or --unbind");
        Devices set;
        check(set.h!=INVALID_HANDLE_VALUE,"information set");
        SP_DEVINFO_DATA dev={};dev.cbSize=sizeof(dev);
        check(SetupDiOpenDeviceInfoW(set.h,id,nullptr,0,&dev),"open MI_00 information");
        verify(dev,undo);
        SP_DRVINFO_DATA_W drv={};
        if(!undo) drv=candidate(set.h,dev);
        verify(dev,undo);
        if(!apply && !undo){wprintf(L"Plan only. No driver change.\n");return 0;}
        BOOL reboot=FALSE;
        wprintf(L"DiInstallDevice %ls %ls\n",argv[1],id);fflush(stdout);
        check(DiInstallDevice(nullptr,set.h,&dev,undo?nullptr:&drv,undo?DIIDFLAG_INSTALLNULLDRIVER:0,&reboot),"DiInstallDevice");
        wprintf(L"DiInstallDevice success, reboot requested=%d\n",reboot);
        return reboot?3010:0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 2;}catch(...){return 1;}
}
