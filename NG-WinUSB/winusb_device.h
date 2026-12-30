// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <cfgmgr32.h>
#include <winusb.h>
#include <array>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>
#include <cstring>
#ifdef SIMULATE_USB
#include "fake_winusb.h"
#endif

extern "C" int clock_start(unsigned alt);
extern "C" unsigned clock_bytes(void);
extern "C" int clock_feedback(const UCHAR* bytes);

static void need(bool ok,const char* why) { if(!ok) throw std::runtime_error(why); }
static void win(BOOL ok,const char* op) {
    if(!ok) {
        const auto err=GetLastError();
        throw std::runtime_error(std::string(op)+" Win32="+std::to_string(err));
    }
}
static inline bool matches(const wchar_t* id){
    constexpr wchar_t prefix[]=L"USB\\VID_041E&PID_3F04&MI_00\\";
    return !_wcsnicmp(id,prefix,_countof(prefix)-1) && id[_countof(prefix)-1]!=0;
}
#ifndef SIMULATE_USB
#include "device_0404.h"
static inline std::wstring locate(const GUID& guid) {
    return emu0404::path(guid);
}
#endif

struct Device {
#ifdef EMU_PANEL
    UCHAR expectedClock=0;
#endif
    bool verbose=true;
    HANDLE fd=INVALID_HANDLE_VALUE;
    WINUSB_INTERFACE_HANDLE base=nullptr,out=nullptr,in=nullptr;
    bool changed=false, inputChanged=false;
    UCHAR target=1; // EU12: 0=44.1, 1=48, 2=88.2, 3=96, 4=176.4, 5=192 kHz
    bool digital=false;
    unsigned stride() const {return digital?12u:6u;}
    unsigned packets() const {return target>=(digital?2:4)?2u:1u;}
    ULONG capacity() const {
        if(digital){
            constexpr ULONG quad[]={544,592,544,592};
            need(target<4,"S/PDIF rate unavailable");
            return quad[target];
        }
        constexpr ULONG sizes[]={274,298,538,586,538,586};
        need(target<6,"Unsupported rate ID");
        return sizes[target];
    }
    ~Device() {
        if(changed && !WinUsb_SetCurrentAlternateSetting(out,0))
            fprintf(stderr,"WARNING: could not park IF1: %lu\n",GetLastError());
        if(inputChanged && !WinUsb_SetCurrentAlternateSetting(in,0))
            fprintf(stderr,"WARNING: could not park IF2: %lu\n",GetLastError());
        if(in) WinUsb_Free(in);
        if(out) WinUsb_Free(out);
        if(base) WinUsb_Free(base);
        if(fd!=INVALID_HANDLE_VALUE) CloseHandle(fd);
    }
    void open(const std::wstring& path) {
        fd=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OVERLAPPED,nullptr);
        win(fd!=INVALID_HANDLE_VALUE,"CreateFile exclusive");
        win(WinUsb_Initialize(fd,&base),"WinUsb_Initialize");
        USB_DEVICE_DESCRIPTOR d={};
        ULONG got=0;
        win(WinUsb_GetDescriptor(base,USB_DEVICE_DESCRIPTOR_TYPE,0,0,
                                 reinterpret_cast<PUCHAR>(&d),sizeof d,&got),"device descriptor");
        need(got==sizeof d && d.idVendor==0x041e && d.idProduct==0x3f04,"Device identity mismatch");
        UCHAR speed=0;
        got=sizeof speed;
        win(WinUsb_QueryDeviceInformation(base,DEVICE_SPEED,&got,&speed),"USB speed");
        need(speed==HighSpeed,"USB High Speed required");
        if(verbose) printf("USB %04X:%04X bcdDevice=%04X High Speed\n",d.idVendor,d.idProduct,d.bcdDevice);
        win(WinUsb_GetAssociatedInterface(base,0,&out),"get IF1");
        win(WinUsb_GetAssociatedInterface(base,1,&in),"get IF2");
        for(unsigned i=0;i<3;i++){
            const auto h=i==0?base:(i==1?out:in);
            USB_INTERFACE_DESCRIPTOR d0={};
            win(WinUsb_QueryInterfaceSettings(h,0,&d0),"alt descriptor");
            need(d0.bInterfaceNumber==i && d0.bAlternateSetting==0 &&
                 d0.bInterfaceClass==255 && d0.bInterfaceSubClass==(i?2:1),"Interface layout mismatch");
            UCHAR alt=255;
            win(WinUsb_GetCurrentAlternateSetting(h,&alt),"current alt");
            if(verbose) printf("IF%u active alt %u\n",i,alt);
            need(!alt,"Not idle. No streaming test permitted.");
        }
    }
    // Two clock reads or the rate selector of one active audio interface.
    UCHAR clock(bool source, bool reassert=false) {
        need(!reassert || ((changed || inputChanged) && !source && target<6),"Unexpected SET_CUR request");
        WINUSB_SETUP_PACKET s={};
        s.RequestType=reassert?0x21:0xA1;
        s.Request=reassert?1:0x81;
        s.Value=source?0x0200:0x0300; s.Index=source?0x0d00:0x0c00; s.Length=1;
        UCHAR b=reassert?target:255;
        ULONG got=0;
        win(WinUsb_ControlTransfer(base,s,&b,1,&got,nullptr),reassert?"SET_CUR":"GET_CUR");
        need(got==1,"Short control transfer");
        return b;
    }
    void check_clocks(bool insist) {
        const UCHAR source=clock(true),rate=clock(false);
        if(verbose) printf("EU13 clock=%u EU12 rate_id=%u (0=44.1 kHz, 1=48 kHz, 2=88.2 kHz, 3=96, 4=176.4, 5=192 kHz)\n",source,rate);
#ifdef EMU_PANEL
        if(insist) need(source==expectedClock && rate==target,"Clock or sample rate differs. Stop.");
#else
        if(insist) need(source==0 && rate==target,"Clock or sample rate differs. Stop.");
#endif
    }
#ifndef SIMULATE_USB
    // Read-only. Same vendor IN setup packet as the two Linux captures.
    void details() {
        std::array<UCHAR,4096> config{};
        ULONG got=0;
        win(WinUsb_GetDescriptor(base,USB_CONFIGURATION_DESCRIPTOR_TYPE,0,0,
            config.data(),static_cast<ULONG>(config.size()),&got),"configuration descriptor");
        need(got>=9 && got<=config.size() && config[1]==2,"configuration length");
        printf("Configuration %lu bytes: ",got);
        for(ULONG i=0;i<got;++i) printf("%02X",config[i]);
        puts("");
        WINUSB_INTERFACE_HANDLE midi=nullptr;
        if(WinUsb_GetAssociatedInterface(base,2,&midi)){
            USB_INTERFACE_DESCRIPTOR m={};
            if(WinUsb_QueryInterfaceSettings(midi,0,&m)){
                printf("IF%u MIDI alt=%u endpoints=%u\n",m.bInterfaceNumber,m.bAlternateSetting,m.bNumEndpoints);
                for(UCHAR i=0;i<m.bNumEndpoints;++i){
                    WINUSB_PIPE_INFORMATION pipe={};
                    if(WinUsb_QueryPipe(midi,0,i,&pipe))
                        printf("MIDI ep=%02X type=%d packet=%u\n",pipe.PipeId,pipe.PipeType,pipe.MaximumPacketSize);
                }
            }
            WinUsb_Free(midi);
        }else printf("IF3 unavailable Win32=%lu\n",GetLastError());
        std::array<UCHAR,32> data{};
        WINUSB_SETUP_PACKET s={};
        s.RequestType=0xc3; s.Request=1; s.Length=32;
        got=0;
        fflush(stdout);
        win(WinUsb_ControlTransfer(base,s,data.data(),32,&got,nullptr),"firmware IN C3 01");
        need(got>=8 && got<=32,"invalid firmware length");
        printf("Firmware %lu bytes: ",got);
        for(ULONG i=0;i<got;++i)printf("%02X",data[i]);
        const unsigned date=data[4]+256u*data[5];
        printf("\nFirmware %u.%02u date %04u-%02u-%02u\n",static_cast<unsigned>(data[7]),
            static_cast<unsigned>(data[6]),2000+(date>>9),(date>>5)&15,date&31);
    }
#endif
    void inspect() {
        for(auto h:{out,in}) {
            for(UCHAR a=1;a<=16;++a) {
                USB_INTERFACE_DESCRIPTOR d={};
                win(WinUsb_QueryInterfaceSettings(h,a,&d),"PCM descriptor");
                need(d.bAlternateSetting==a && d.bInterfaceNumber==(h==out?1:2),"Incorrect PCM descriptor");
                for(UCHAR k=0;k<d.bNumEndpoints;++k){
                    WINUSB_PIPE_INFORMATION_EX p={};
                    win(WinUsb_QueryPipeEx(h,a,k,&p),"QueryPipeEx");
                    printf("IF%u alt=%u ep=%02X interval=%u packet=%u max=%lu\n",
                           d.bInterfaceNumber,a,p.PipeId,p.Interval,p.MaximumPacketSize,p.MaximumBytesPerInterval);
                }
            }
        }
    }
    void enable() {
        check_clocks(true);
        UCHAR alt=target?3:1;
        win(WinUsb_SetCurrentAlternateSetting(out,alt),"select playback alt");
        changed=true;
        bool audio=false,feedback=false;
        for(UCHAR k=0;k<2;k++){
            WINUSB_PIPE_INFORMATION_EX p={};
            win(WinUsb_QueryPipeEx(out,alt,k,&p),"active pipe");
            need(p.PipeType==UsbdPipeTypeIsochronous && p.Interval==4,"Unexpected pipe type/interval");
            if(p.PipeId==1 && p.MaximumBytesPerInterval==capacity()) audio=true;
            if(p.PipeId==0x81 && p.MaximumBytesPerInterval==4) feedback=true;
        }
        need(audio && feedback,"WinUSB limits differ from Mint");
        clock(false,true);
        check_clocks(true);
    }
    void park(){
        win(WinUsb_SetCurrentAlternateSetting(out,0),"park IF1");
        changed=false;
        check_clocks(true);
    }
};

// Reap before freeing any registered storage. Never reuse an outstanding slot.
struct Slot {
    Device* device=nullptr;
    WINUSB_ISOCH_BUFFER_HANDLE buffer=nullptr;
    OVERLAPPED ov={};
    USBD_ISO_PACKET_DESCRIPTOR parts[2]{};
    USBD_ISO_PACKET_DESCRIPTOR& packet=parts[0];
    unsigned count=1;
    UCHAR data[2*592]={};
    bool pending=false,fb=false,capture=false;
    DWORD length=0,completionError=0,wireLength=0;
    ULONG desired=0,after=0;
    bool scheduled=false;
    Slot()=default;
    Slot(const Slot&)=delete;
    ~Slot(){
        if(pending){
            CancelIoEx(device->fd,&ov);
            DWORD ignored=0;
            // A DLL must never kill its host or release storage still owned by USB.
            GetOverlappedResult(device->fd,&ov,&ignored,TRUE);
        }
        if(buffer && !WinUsb_UnregisterIsochBuffer(buffer))
            fprintf(stderr,"UnregisterIsochBuffer failed: %lu\n",GetLastError());
        if(capture) SecureZeroMemory(data,sizeof(data));
        if(ov.hEvent) CloseHandle(ov.hEvent);
    }
    void init(Device& d,bool feedback,bool input=false) {
        need(!input || !feedback,"Ambiguous IN pipe");
        device=&d; fb=feedback; capture=input; count=fb?1:d.packets();
        ov.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        win(ov.hEvent!=nullptr,"event");
        win(WinUsb_RegisterIsochBuffer(input?d.in:d.out,input?0x82:(fb?0x81:1),data,fb?4:count*d.capacity(),&buffer),"register");
    }
    using Fill = int (*)(void*,UCHAR*,unsigned long,unsigned int);
    void unpackPair(){
        // High-speed IN has two length-tagged packets per millisecond.
        // Keep the entire transfer private until both headers are valid.
        const ULONG cap=device->capacity();
        bool ok=true;
        DWORD total=0;
        for(unsigned j=0;j<2;j++){
            auto& p=parts[j];
            if(p.Status || p.Offset!=j*cap || p.Length<cap-2*device->stride() || p.Length>cap ||
               (p.Length-4)%device->stride()){ok=false;break;}
            DWORD prefix=0;
            memcpy(&prefix,data+p.Offset,4);
            if(prefix!=p.Length){ok=false;break;}
            total+=p.Length-4;
        }
        if(ok){
            memmove(data,data+4,parts[0].Length-4);
            memmove(data+parts[0].Length-4,data+parts[1].Offset+4,parts[1].Length-4);
            packet.Length=total;
        }else{packet.Length=0;packet.Status=0;} // pump rejects after warm-up
    }
    void prepare(Fill fill=nullptr,void* context=nullptr) {
        need(!pending,"Slot still pending");
        HANDLE event=ov.hEvent;
        ov={}; ov.hEvent=event;
        win(ResetEvent(event),"reset event");
        parts[0]={};parts[1]={}; completionError=0;
        if(fb) memset(data,0,4);
        if(capture) SecureZeroMemory(data,sizeof(data));
        length=capture?count*device->capacity():(fb?4:clock_bytes());
        need(fb || capture || (length>=count*(device->capacity()-4-2*device->stride()) && length<=count*(device->capacity()-4) && length%device->stride()==0),
             "OUT length out of range");
        wireLength=length;
        if(!capture && !fb){
            memset(data,0,length);
            if(fill && fill(context,data,length,length/device->stride())) memset(data,0,length);
            if(count==2){
                // WinUSB OUT splits at MaximumBytesPerInterval. Reserve the
                // four bytes after the last complete frame of packet one.
                const ULONG cap=device->capacity();
                memmove(data+cap,data+cap-4,length-cap+4);
                memset(data+cap-4,0,4);
                wireLength+=4;
            }
        }
    }
    void submit(bool link,bool explicitFrames,ULONG frame,Fill fill=nullptr,void* context=nullptr) {
        prepare(fill,context);
        dispatch(link,explicitFrames,frame);
    }
    void dispatch(bool link,bool explicitFrames,ULONG frame){
        need(!pending,"Dispatch while pending");
        desired=after=frame;
        scheduled=explicitFrames;
        BOOL sent;
        if(scheduled) {
            sent=(fb||capture) ? WinUsb_ReadIsochPipe(buffer,0,length,&after,count,parts,&ov)
                    : WinUsb_WriteIsochPipe(buffer,0,wireLength,&after,&ov);
        } else {
            sent=(fb||capture) ? WinUsb_ReadIsochPipeAsap(buffer,0,length,link,count,parts,&ov)
                    : WinUsb_WriteIsochPipeAsap(buffer,0,wireLength,link,&ov);
        }
        if(!sent) {
            const DWORD err=GetLastError();
            if(err!=ERROR_IO_PENDING) throw std::runtime_error(std::string(capture?"IN":(fb?"Feedback":"OUT"))+
                " submit bytes="+std::to_string(length)+" continue="+std::to_string(link)+" Win32="+std::to_string(err));
        }
        pending=true;
    }
    DWORD finish(bool startupIn=false,bool callerValidatesFeedback=false){
        need(pending && WaitForSingleObject(ov.hEvent,500)==WAIT_OBJECT_0,"ISO completion timeout");
        DWORD got=0;
        if(!WinUsb_GetOverlappedResult(device->base,&ov,&got,FALSE)){
            DWORD err=GetLastError();
            if(err!=ERROR_IO_INCOMPLETE) pending=false;
            if(capture && startupIn && err==ERROR_GEN_FAILURE && packet.Status==USBD_STATUS_BABBLE_DETECTED
               && scheduled && after==desired+1u){
                // Never pass a failed packet to the PCM decoder, even during warmup.
                completionError=err; packet.Length=0; return 0;
            }
            fprintf(stderr,"%s frame=%lu status=%08lX length=%lu offset=%lu requested=%lu\n",
                    capture?"IN":(fb?"FB":"OUT"),desired,packet.Status,packet.Length,packet.Offset,length);
            SetLastError(err);
            win(FALSE,capture?"IN result":(fb?"feedback result":"OUT result"));
        }
        pending=false;
        if(scheduled && after!=desired+1u) {
            fprintf(stderr,"%s frame=%lu next=%lu\n",capture?"IN":(fb?"FB":"OUT"),desired,after);
            throw std::runtime_error("Unexpected next USB frame");
        }
        if(capture){
            if(count==2)unpackPair();
            if(packet.Status!=0 || packet.Length>length || packet.Offset!=0){
                fprintf(stderr,"IN frame=%lu status=%08lX length=%lu offset=%lu\n",desired,packet.Status,packet.Length,packet.Offset);
                throw std::runtime_error("Invalid capture packet");
            }
        }else if(fb){
            // A successful empty feedback interval is not a new speed sample.
            if(packet.Status!=0 || (packet.Length!=0 && packet.Length!=4) || packet.Offset!=0 ||
               (packet.Length==4 && !callerValidatesFeedback && !clock_feedback(data))){
                fprintf(stderr,"Feedback status=%08lX length=%lu offset=%lu raw=%02X%02X%02X%02X\n",
                        packet.Status,packet.Length,packet.Offset,data[3],data[2],data[1],data[0]);
                throw std::runtime_error("Missing or rejected feedback packet");
            }
        } else {
            // Isochronous WinUsb_GetOverlappedResult normally returns zero bytes.
            // Only successful completion is evidence for OUT. IN uses packet.Length.
            if(count==2){
                const ULONG cap=device->capacity();
                memmove(data+cap-4,data+cap,length-cap+4);
            }
            if(got!=0 && got!=wireLength) {
                fprintf(stderr,"OUT requested=%lu reported=%lu\n",length,got);
                throw std::runtime_error("OUT completion length inconclusive");
            }
        }
        return got;
    }
};
