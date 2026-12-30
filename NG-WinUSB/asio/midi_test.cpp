// SPDX-License-Identifier: GPL-3.0-or-later
// Fake only IF3 at the WinUSB boundary. No enumeration or physical handles.
#include "winusb_device.h"
#include <thread>
#include <atomic>
#include <stdexcept>
namespace fake {
unsigned writes=0,reads=0,cancels=0;
bool bad=false,hold=false;
std::atomic<bool> issued{false};
UCHAR captured[512]{};
BOOL associated(WINUSB_INTERFACE_HANDLE,UCHAR n,WINUSB_INTERFACE_HANDLE* h){
    *h=reinterpret_cast<WINUSB_INTERFACE_HANDLE>(&writes);return n==2;
}
BOOL descriptor(WINUSB_INTERFACE_HANDLE,UCHAR,USB_INTERFACE_DESCRIPTOR* d){
    d->bInterfaceNumber=3;d->bNumEndpoints=2;return TRUE;
}
BOOL query(WINUSB_INTERFACE_HANDLE,UCHAR,UCHAR i,WINUSB_PIPE_INFORMATION* info){
    info->PipeId=i?0x85:0x05;info->PipeType=UsbdPipeTypeBulk;info->MaximumPacketSize=bad?64:512;return TRUE;
}
BOOL release(WINUSB_INTERFACE_HANDLE){return TRUE;}
BOOL read(WINUSB_INTERFACE_HANDLE,UCHAR id,UCHAR* bytes,ULONG count,ULONG*,OVERLAPPED* ov){
    if(id!=0x85||count!=512)throw std::runtime_error("MIDI IN");
    if(!reads++){
        const UCHAR message[]={0x0b,0xb0,0x01,0x55,0xf,0xf8,0,0};
        memcpy(bytes,message,sizeof message);ov->InternalHigh=sizeof message;SetEvent(ov->hEvent);
    }
    SetLastError(ERROR_IO_PENDING);return FALSE;
}
BOOL write(WINUSB_INTERFACE_HANDLE,UCHAR id,UCHAR* bytes,ULONG count,ULONG*,OVERLAPPED* ov){
    if(id!=5||count>sizeof captured)throw std::runtime_error("MIDI OUT");
    memcpy(captured,bytes,count);++writes;
    if(hold){issued=true;SetLastError(ERROR_IO_PENDING);return FALSE;}
    ov->InternalHigh=count;return TRUE;
}
BOOL complete(WINUSB_INTERFACE_HANDLE,OVERLAPPED* ov,ULONG* n,BOOL){*n=ULONG(ov->InternalHigh);return TRUE;}
BOOL cancelled(HANDLE,OVERLAPPED*){++cancels;return TRUE;}
BOOL joined(HANDLE,OVERLAPPED*,DWORD*,BOOL){return TRUE;}
}
#define WinUsb_GetAssociatedInterface fake::associated
#define WinUsb_QueryInterfaceSettings fake::descriptor
#define WinUsb_QueryPipe fake::query
#define WinUsb_Free fake::release
#define WinUsb_ReadPipe fake::read
#define WinUsb_WritePipe fake::write
#define WinUsb_GetOverlappedResult fake::complete
#define CancelIoEx fake::cancelled
#define GetOverlappedResult fake::joined
#include "midi_usb.h"
using namespace midi0404;
static bool ready(Channel& ch){
    Guard g(ch.mutex.value);return ch.p->online!=0;
}
static void client(Names& names){
    Channel ch(names);ch.start();
    UCHAR b[512]{};
    bool found=false;
    for(int i=0;i<200;i++){
        if(ch.read(b,sizeof b)==8){found=true;break;}
    }
    need(found && b[1]==0xb0 && b[3]==0x55 && b[5]==0xf8,"input bytes");
    for(unsigned n=0;n<512;n+=4){b[n]=11;b[n+1]=0xb0;b[n+2]=7;b[n+3]=UCHAR(n/4);}
    need(!ch.write(b,3)&&!ch.write(b,513)&&ch.write(b,512),"acknowledged transfer");
    DWORD counts[3]{};
    // The test client owns the lifetime mutex, so inspect its page directly.
    {Guard g(ch.mutex.value);counts[0]=ch.p->received;counts[1]=ch.p->sent;counts[2]=ch.p->loss;}
    need(counts[0]==2 && counts[1]==128 && !counts[2],"MIDI counters");
    ch.stop();
}
static void owner(Names& names){
    Channel channel(names);Gate gate(names);
    need(gate.usb.acquire(),"idle acquisition");
    need(WaitForSingleObject(channel.enable.value,5000)==WAIT_OBJECT_0,"activation");
    Device d;
    Handle stop;stop.set(CreateEventW(nullptr,TRUE,FALSE,nullptr));
    pump(d,channel,stop.value,gate.yield.value);
    need(!ready(channel) && fake::cancels==1,"close and reap pending read");
    need(fake::writes==1 && fake::captured[511]==127 && fake::captured[510]==7,"output bytes");
}
int wmain(int argc,wchar_t** argv){
    try{
        std::wstring id=argc==3?argv[2]:std::to_wstring(GetCurrentProcessId());
        need(id.size()<=40&&id.find_first_not_of(L"0123456789abcdef")==std::wstring::npos,"test token");
        Names names(L"midi.test."+id+L".");
        if(argc==3){
            if(wcscmp(argv[1],L"--owner")==0)owner(names);
            else if(wcscmp(argv[1],L"--client")==0)client(names);
            else return 3;
            return 0;
        }
        Queue queue{};UCHAR test[512]{};
        for(unsigned j=0;j<capacity/packet;j++)need(queue.append(test,packet),"queue capacity");
        need(!queue.append(test,4)&&!queue.append(test,3),"bounded queue");
        need(queue.take(test,4)==4 && queue.append(test,4),"ring wrap");
        Channel bridge(names);Channel usb(names);
        Device d;
        fake::bad=true;
        try{Interface it;it.open(d);return 4;}catch(const std::runtime_error&){}
        fake::bad=false;
        std::atomic<bool> ok{false};
        std::thread launch([&]{try{owner(names);ok=true;}catch(const std::exception& e){fprintf(stderr,"Owner: %s\n",e.what());}});
        try{client(names);}catch(...){launch.join();throw;}
        launch.join();need(ok,"duplex/close");
        bridge.start();
        {
            Epoch epoch(usb);
            need(epoch.input(nullptr,0)&&ready(usb),"active generation");
            need(epoch.input(test,4),"input");
        }
        need(!ready(bridge)&&!bridge.read(test,4)&&!bridge.write(test,4),"no stale data after handoff");
        bridge.stop();
        // Preempt MIDI-only ownership with a simulated DAW. Both the
        // outstanding bulk read and write must be cancelled on IF3 only.
        fake::hold=true;ok=false;bridge.start();
        Handle stop;stop.set(CreateEventW(nullptr,TRUE,FALSE,nullptr));
        std::thread worker([&]{
            try{
                Gate gate(names);need(gate.usb.acquire(),"idle lock");
                pump(d,usb,stop.value,gate.yield.value);ok=true;
            }catch(...){}
        });
        for(int i=0;i<1000&&!ready(bridge);i++)Sleep(1);
        std::atomic<bool> ack{true};
        std::thread sender([&]{try{ack=bridge.write(test,4);}catch(...){}});
        for(int i=0;i<1000&&!fake::issued;i++)Sleep(1);
        bool takeover=false;
        try{Gate daw(names);daw.priority();takeover=true;}catch(...){}
        SetEvent(stop.value);worker.join();sender.join();
        need(ok&&takeover&&!ack&&fake::cancels==3,"preemption cancels unconfirmed bytes");
        bridge.stop();
        puts("PASS MIDI framing, duplex, queue bounds, disconnect, no replay, priority");
        return 0;
    }catch(const std::exception& e){fprintf(stderr,"MIDI: %s\n",e.what());return 2;}
}
