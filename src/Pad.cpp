#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <setupapi.h>
extern "C" {
#include <hidsdi.h>
}
#include "Pad.h"
#include "SpacetimeState.h"
namespace spacetime {
namespace {
SRWLOCK stateLock=SRWLOCK_INIT;
Sample latest{};
void publish(Sample s) {
    AcquireSRWLockExclusive(&stateLock);
    latest=s;
    ReleaseSRWLockExclusive(&stateLock);
}

// Standalone fallback for USB only. With the optional SAD bridge, SAD is
// the sole writer on both transports and this path never opens for output.
alignas(8) volatile LONG64 directLease=0;

struct UsbIndicator {
    HANDLE output=INVALID_HANDLE_VALUE;
    HANDLE event=nullptr;
    UsbLampState lamp{};
    uint64_t retryAt{};
    bool reported{};
    ~UsbIndicator() {
        if(output!=INVALID_HANDLE_VALUE) CloseHandle(output);
        if(event) CloseHandle(event);
    }
    bool send(const wchar_t* path, unsigned size,Lamp command) {
        BYTE packet[64]{};
        if(!usbIndicator(packet,size,command)) return false;
        if(!event) event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if(!event) return false;
        if(output==INVALID_HANDLE_VALUE) {
            output=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                               nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
            if(output==INVALID_HANDLE_VALUE) return false;
        }
        ResetEvent(event);
        OVERLAPPED ov{}; ov.hEvent=event;
        DWORD count=0;
        bool ok=WriteFile(output,packet,size,&count,&ov)!=FALSE;
        if(!ok && GetLastError()==ERROR_IO_PENDING) {
            if(WaitForSingleObject(event,40)!=WAIT_OBJECT_0) CancelIoEx(output,&ov);
            // Keep the packet, event and OVERLAPPED alive until completion.
            ok=GetOverlappedResult(output,&ov,&count,TRUE)!=FALSE;
        }
        if(ok && (count==size || (count+1==size &&
           GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"wine_get_version")))) return true;
        CloseHandle(output); output=INVALID_HANDLE_VALUE;
        return false;
    }
    void sync(const wchar_t* path,unsigned size,bool pressed,uint64_t now) {
        const auto lease=static_cast<uint64_t>(InterlockedCompareExchange64(&directLease,0,0));
        const auto command=now<(lease>>2)?static_cast<Lamp>(lease&3):Release;
        if(now<retryAt) return;
        const Lamp todo=lamp.desired(command,pressed,now);
        if(todo==Release) return;
        if(send(path,size,todo)) {
            lamp.applied=todo;
            reported=false;
        } else {
            retryAt=now+2000;
            lamp.applied=todo==Off?Steady:Release;
            if(!reported) message("USB mute LED unavailable. Input remains enabled.");
            reported=true;
        }
    }
};

struct Pad {
    HANDLE device=INVALID_HANDLE_VALUE;
    UsbIndicator indicator{};
    unsigned outputSize{};
    wchar_t devicePath[2048]{};
    bool edge{};
    unsigned length{};
    ~Pad() { if(device!=INVALID_HANDLE_VALUE) CloseHandle(device); }
    bool open(const wchar_t* path) {
        HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,
                              OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
        if(h==INVALID_HANDLE_VALUE) return false;
        HIDD_ATTRIBUTES attr{}; attr.Size=sizeof(attr);
        PHIDP_PREPARSED_DATA pp=nullptr;
        HIDP_CAPS caps{};
        bool valid=HidD_GetAttributes(h,&attr) && attr.VendorID==0x054c &&
            (attr.ProductID==0x0ce6 || attr.ProductID==0x0df2) &&
            HidD_GetPreparsedData(h,&pp) && HidP_GetCaps(pp,&caps)==HIDP_STATUS_SUCCESS &&
            caps.UsagePage==1 && caps.Usage==5 &&
            (caps.InputReportByteLength==64 || caps.InputReportByteLength==78);
        if(pp) HidD_FreePreparsedData(pp);
        if(!valid) { CloseHandle(h); return false; }
        if(lstrlenW(path)>=int(sizeof(devicePath)/sizeof(*devicePath))) {CloseHandle(h);return false;}
        lstrcpynW(devicePath,path,2048);
        outputSize=caps.OutputReportByteLength;
        edge=attr.ProductID==0x0df2; device=h; length=caps.InputReportByteLength;
        return true;
    }
};
bool discover(Pad& pad, DWORD& previous) {
    GUID cls{}; HidD_GetHidGuid(&cls);
    auto list=SetupDiGetClassDevsW(&cls,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
    if(list==INVALID_HANDLE_VALUE) return false;
    SP_DEVICE_INTERFACE_DATA face{}; face.cbSize=sizeof(face);
    bool found=false;
    // After a timeout try the other transport before reopening a stale path.
    wchar_t fallback[2048]{};
    const DWORD avoid=previous;
    previous=MAXDWORD;
    for (DWORD i=0; SetupDiEnumDeviceInterfaces(list,nullptr,&cls,i,&face); ++i) {
        alignas(SP_DEVICE_INTERFACE_DETAIL_DATA_W) BYTE storage[4096]{};
        auto detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(storage);
        detail->cbSize=sizeof(*detail);
        if(!SetupDiGetDeviceInterfaceDetailW(list,&face,detail,sizeof(storage),nullptr,nullptr)) continue;
        // Do not open unrelated HID collections.
        wchar_t lowerPath[2048]{};
        if(!lstrcpynW(lowerPath,detail->DevicePath,2048)) continue;
        CharLowerBuffW(lowerPath,DWORD(lstrlenW(lowerPath)));
        if (!wcsstr(lowerPath,L"vid_054c") && !wcsstr(lowerPath,L"vid&0002054c") &&
            !wcsstr(lowerPath,L"vid&0001054c") && !wcsstr(lowerPath,L"vid&054c")) continue;
        if(i==avoid) { lstrcpynW(fallback,detail->DevicePath,2048); continue; }
        if (pad.open(detail->DevicePath)) { previous=i; found=true; break; }
    }
    if(!found && fallback[0] && pad.open(fallback)) { previous=avoid; found=true; }
    SetupDiDestroyDeviceInfoList(list);
    return found;
}
// A single outstanding read, with storage kept alive until cancellation completes.
bool report(HANDLE device,HANDLE event,BYTE* buf,DWORD length,DWORD& got) {
    OVERLAPPED io{}; io.hEvent=event;
    ResetEvent(event);
    if (ReadFile(device,buf,length,&got,&io)) return true;
    if (GetLastError()!=ERROR_IO_PENDING) return false;
    if (WaitForSingleObject(event,650)!=WAIT_OBJECT_0) {
        CancelIoEx(device,&io);
        GetOverlappedResult(device,&io,&got,TRUE);
        return false;
    }
    return GetOverlappedResult(device,&io,&got,FALSE)!=0;
}
DWORD WINAPI run(LPVOID) {
    HANDLE event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if(!event) {message("Reader unavailable: event creation failed."); return 1;}
    unsigned gen=0;
    bool announcedWait=false;
    DWORD previous=MAXDWORD;
    for(;;) {
        Pad pad;
        if(!discover(pad,previous)) {
            if(!announcedWait) message("Waiting for a physical DualSense or DualSense Edge.");
            announcedWait=true;
            Sleep(800); continue;
        }
        Wire last=Wire::Offline;
        uint64_t lastGood=GetTickCount64();
        bool basic=false;
        for(;;) {
            BYTE bytes[78]{}; DWORD count=0;
            if(!report(pad.device,event,bytes,pad.length,count) || !count) break;
            Mask buttons=0;
            auto wire=decode(bytes,count,pad.edge,buttons);
            auto now=GetTickCount64();
            if(wire==Wire::Offline) {
                if(last!=Wire::Offline) {publish({}); last=Wire::Offline;}
                if(!basic && !announcedWait) {
                    message("Waiting for full reports (id=%02X bytes=%lu). For Bluetooth, enable SAD.",bytes[0],count);
                    basic=true;
                }
                if(now-lastGood>=1800) {announcedWait=true; break;}
                continue;
            }
            if (wire!=last || now-lastGood>100) {
                ++gen;
                message("Input ready: %s %s session=%u",pad.edge?"Edge":"DualSense",
                    wire==Wire::USB?"USB":"Bluetooth",gen);
                last=wire;
            }
            lastGood=now; announcedWait=false;
            publish({buttons,gen,now,wire});
            if(wire==Wire::USB) pad.indicator.sync(pad.devicePath,pad.outputSize,(buttons&Mute)!=0,now);
        }
        publish({});
        if(last!=Wire::Offline) message("Controller disconnected or stopped reporting. Waiting for reconnect.");
        Sleep(150);
    }
}
}
void requestUsbLamp(unsigned command) {
    const uint64_t state=command ? ((GetTickCount64()+2000)<<2)|command : 0;
    InterlockedExchange64(&directLease,static_cast<LONG64>(state));
}
Sample sample() {
    AcquireSRWLockShared(&stateLock);
    Sample result=latest;
    ReleaseSRWLockShared(&stateLock);
    return result;
}
bool startReader() {
    // The SFSE DLL is pinned for the lifetime of the process. No loader-lock waits.
    HANDLE thread=CreateThread(nullptr,0,run,nullptr,0,nullptr);
    if(!thread) return false;
    CloseHandle(thread); return true;
}
}
