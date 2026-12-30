// SPDX-License-Identifier: GPL-3.0-or-later
#include "midi_usb.h"
#include <memory>
namespace {
struct Host {
    midi0404::Names names;
    midi0404::Channel port{names};
#ifdef EMU_MIDI_TEST
    explicit Host(const std::wstring& token):names(L"midi.test."+token+L"."){port.start();}
#else
    midi0404::Worker idle;
    Host(){port.start();idle.begin(nullptr);}
#endif
    ~Host(){try{port.stop();}catch(...){}}
};
}
// The Go host pins the opening thread through close. It joins all active
// USB/IP requests before releasing this handle or unloading the DLL.
#ifdef EMU_MIDI_TEST
// Test-only entry point: a separate namespace and no hardware worker.
extern "C" __declspec(dllexport) Host* WINAPI MidiOpenTest(const wchar_t* token){
    try{
        std::wstring value(token);
        if(value.size()!=32 || value.find_first_not_of(L"0123456789abcdef")!=std::wstring::npos)return nullptr;
        return new Host(value);
    }catch(...){return nullptr;}
}
#else
extern "C" __declspec(dllexport) Host* WINAPI MidiOpen(){
    try{return new Host;}catch(...){return nullptr;}
}
#endif
extern "C" __declspec(dllexport) void WINAPI MidiClose(Host* host){delete host;}
extern "C" __declspec(dllexport) int WINAPI MidiRead(Host* host,UCHAR* bytes,unsigned n){
    try{return int(host->port.read(bytes,n));}catch(...){return -1;}
}
extern "C" __declspec(dllexport) int WINAPI MidiWrite(Host* host,const UCHAR* bytes,unsigned n){
    try{return host->port.write(bytes,n)?1:0;}catch(...){return 0;}
}
