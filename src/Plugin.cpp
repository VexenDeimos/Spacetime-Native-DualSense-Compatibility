#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#include <bcrypt.h>
#include <stdio.h>
#include <stdarg.h>
#include <wchar.h>
#include "Pad.h"
#include "Menus.h"
#include "SpacetimeState.h"
#ifdef _MSC_VER
#include <intrin.h>
#pragma intrinsic(_ReturnAddress)
#define CALLER() _ReturnAddress()
#else
#define CALLER() __builtin_return_address(0)
#endif

namespace spacetime {
constexpr uint32_t gameVersion=0x01100F40u; // 1.16.244.0
constexpr wchar_t settingsName[]=L"Spacetime_DualSenseCompatibility.ini";
constexpr wchar_t libraryName[]=L"versionlib-1-16-244-0.bin";
constexpr wchar_t targetName[]=L"BulletTimeNative.dll";
constexpr size_t pathMax=2048;
constexpr size_t imageSize=0xbd000, fileSize=757248;
struct VersionInfo {
    uint32_t dataVersion,pluginVersion;
    char name[256],author[256];
    uint32_t addressFlags,structureFlags,runtimes[16],minimum,reserved,breaking;
};
static_assert(sizeof(VersionInfo)==0x25c && sizeof(void*)==8,"Starfield x64 only");
struct SFSE {
    uint32_t sfse, runtime, interfaceVersion;
    void* (*query)(uint32_t);
};
struct TaskAPI {
    uint32_t version;
    void (*add)(void*);
    void (*permanent)(void*);
};
namespace {
wchar_t logName[pathMax]{};
SRWLOCK logLock=SRWLOCK_INIT;
using KeyFn=SHORT(WINAPI*)(int);
KeyFn original=nullptr;
using BlockFn=bool(*)();
BlockFn frameworkOpen=nullptr;
Binding binding{};
Route route{};
constexpr char actionId[]="Spacetime.ToggleBulletTime";
using RegisterAction=uint32_t(*)(const char*,const char*,const char*);
using QueryAction=uint32_t(*)(const char*);
using QueryBlock=const char*(*)();
using SetLamp=void(*)(unsigned);
QueryAction mappedEdge=nullptr,takeEdge=nullptr;
QueryBlock sadBlock=nullptr;
SetLamp sadLamp=nullptr;
bool enableLamp=true;
bool offerAction=true;
bool registered=false;
uint8_t lastState=255;
Lamp lastDemand=Release;
uintptr_t uiSlot=0, targetBase=0;
bool diagnostics=false;

void beginLog() {
    wchar_t docs[MAX_PATH]{};
    if(FAILED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,docs))) return;
    wchar_t dir[pathMax]{};
    swprintf(dir,pathMax,L"%ls\\My Games\\Starfield\\SFSE\\Logs",docs);
    SHCreateDirectoryExW(nullptr,dir,nullptr);
    if(swprintf(logName,pathMax,L"%ls\\Spacetime_DualSenseCompatibility.log",dir)<0) return;
    HANDLE first=CreateFileW(logName,GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,
                             CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(first!=INVALID_HANDLE_VALUE) CloseHandle(first);
}
}
void message(const char* fmt,...) {
    if(!logName[0]) return;
    char text[500]{},line[610]{};
    va_list ap; va_start(ap,fmt); vsnprintf(text,sizeof(text),fmt,ap); va_end(ap);
    SYSTEMTIME t{}; GetLocalTime(&t);
    snprintf(line,sizeof(line),"[%02u:%02u:%02u.%03u] %s\r\n",
        unsigned(t.wHour),unsigned(t.wMinute),unsigned(t.wSecond),unsigned(t.wMilliseconds),text);
    AcquireSRWLockExclusive(&logLock);
    HANDLE h=CreateFileW(logName,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                         nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h!=INVALID_HANDLE_VALUE) {
        DWORD written=0; WriteFile(h,line,DWORD(strlen(line)),&written,nullptr); CloseHandle(h);
    }
    ReleaseSRWLockExclusive(&logLock);
}
namespace {
bool pluginPath(const wchar_t* leaf,wchar_t* dest) {
    // Prefer the virtual Data tree, so MO2 can provide the INI from another mod.
    HMODULE self=nullptr;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&logName),&self)) return false;
    for (int attempt=0;attempt<2;++attempt) {
        wchar_t path[pathMax]{};
        DWORD n=GetModuleFileNameW(attempt?self:nullptr,path,DWORD(pathMax));
        if(!n || n>=pathMax) continue;
        auto last=wcsrchr(path,L'\\');
        if(!last) continue;
        last[1]=0;
        if(swprintf(dest,pathMax,L"%ls%ls%ls",path,attempt?L"":L"Data\\SFSE\\Plugins\\",leaf)<0) continue;
        if(GetFileAttributesW(dest)!=INVALID_FILE_ATTRIBUTES) return true;
    }
    return false;
}
bool readConfig() {
    wchar_t path[pathMax]{};
    if(!pluginPath(settingsName,path)) {
        message("No companion INI found. Default: Mute, tap.");
        return parse("Mute",0,binding);
    }
    wchar_t wide[96]{};
    auto len=GetPrivateProfileStringW(L"SpacetimeDualSense",L"Shortcut",L"MutedInvalid",wide,96,path);
    if(!len || len>=95) return false;
    char text[96]{};
    for(unsigned i=0;i<len;++i) { if(wide[i]>127) return false; text[i]=char(wide[i]); }
    const auto ms=GetPrivateProfileIntW(L"SpacetimeDualSense",L"HoldMilliseconds",0,path);
    enableLamp=GetPrivateProfileIntW(L"SpacetimeDualSense",L"MuteIndicator",1,path)!=0;
    offerAction=GetPrivateProfileIntW(L"SpacetimeDualSense",L"OfferEdgeAction",1,path)!=0;
    diagnostics=GetPrivateProfileIntW(L"SpacetimeDualSense",L"Diagnostics",0,path)!=0;
    if(!parse(text,ms,binding)) return false;
    message("Shortcut=%s hold=%u ms diagnostics=%d",text,ms,int(diagnostics));
    return true;
}

struct Mapped {
    const BYTE* bytes{};
    size_t length{};
    bool open(const wchar_t* path) {
        HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,
            OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(f==INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER size{}; HANDLE mapping=nullptr;
        if(GetFileSizeEx(f,&size) && size.QuadPart>0 && size.QuadPart<=128LL*1024*1024) {
            length=size_t(size.QuadPart);
            mapping=CreateFileMappingW(f,nullptr,PAGE_READONLY,0,0,nullptr);
        }
        CloseHandle(f);
        if(mapping) {
            bytes=static_cast<const BYTE*>(MapViewOfFile(mapping,FILE_MAP_READ,0,0,0));
            CloseHandle(mapping);
        }
        return bytes!=nullptr;
    }
    ~Mapped() { if(bytes) UnmapViewOfFile(bytes); }
};
template<typename Fn> Fn imported(HMODULE m, const char* symbol) {
    FARPROC p=m?GetProcAddress(m,symbol):nullptr;
    Fn fn=nullptr;
    static_assert(sizeof(fn)==sizeof(p));
    memcpy(&fn,&p,sizeof(fn));
    return fn;
}
bool verified(HMODULE dll) {
    constexpr BYTE expected[]={
        0xe6,0xb6,0x05,0x3a,0x13,0xbd,0xd5,0xff,0xeb,0xfe,0x6b,0xe6,0xd7,0x1c,0xed,0xaf,
        0xcb,0xbe,0x62,0xf5,0xfa,0xf1,0xf9,0xed,0x8c,0x63,0x7a,0xfc,0x12,0x26,0xbe,0xae};
    wchar_t path[pathMax]{};
    auto len=GetModuleFileNameW(dll,path,DWORD(pathMax));
    Mapped binary;
    if(!len || len>=pathMax || !binary.open(path) || binary.length!=fileSize) return false;
    BCRYPT_ALG_HANDLE alg=nullptr;
    BCRYPT_HASH_HANDLE hash=nullptr;
    BYTE digest[32]{};
    bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0 &&
        BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)>=0 &&
        BCryptHashData(hash,const_cast<BYTE*>(binary.bytes),ULONG(binary.length),0)>=0 &&
        BCryptFinishHash(hash,digest,32,0)>=0 && memcmp(digest,expected,sizeof(expected))==0;
    if(hash) BCryptDestroyHash(hash);
    if(alg) BCryptCloseAlgorithmProvider(alg,0);
    if(!ok) return false;
    const auto base=reinterpret_cast<const BYTE*>(dll);
    const auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE || dos->e_lfanew<0 || dos->e_lfanew>0x800) return false;
    const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE || nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64 ||
       nt->FileHeader.TimeDateStamp!=0x6b22b8cc || nt->OptionalHeader.SizeOfImage!=imageSize) return false;
    auto v=reinterpret_cast<const VersionInfo*>(GetProcAddress(dll,"SFSEPlugin_Version"));
    if(reinterpret_cast<const BYTE*>(v)!=base+0x78fb0 || v->pluginVersion!=0x01030000 ||
       v->runtimes[0]!=gameVersion || strncmp(v->name,"BulletTimeNative",sizeof(v->name))!=0) return false;
    // Verify that the loaded toggle and all four capture paths still call the reviewed slot.
    auto usesSlot=[base](uintptr_t ret) {
        int32_t rel=0; memcpy(&rel,base+ret-4,4);
        return base[ret-6]==0xff && base[ret-5]==0x15 && intptr_t(ret)+rel==intptr_t(slotRva);
    };
    for(auto x:captureReturns) if(!usesSlot(x)) return false;
    if(!matchesActiveFlag(base+activeWrite,base+activeRead)) return false;
    const auto section=IMAGE_FIRST_SECTION(nt);
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i) {
        const auto& sec=section[i];
        if(!(sec.Characteristics & IMAGE_SCN_MEM_EXECUTE) || sec.VirtualAddress>pollRva) continue;
        size_t at=pollRva-sec.VirtualAddress;
        constexpr size_t bytes=26;
        if(at+bytes>sec.SizeOfRawData || size_t(sec.PointerToRawData)+at+bytes>binary.length) continue;
        return usesSlot(pollReturn) && !memcmp(base+pollRva,binary.bytes+sec.PointerToRawData+at,bytes);
    }
    return false;
}
bool prepareStandaloneUI(const uint8_t*,size_t,uintptr_t,size_t);
bool resolveUI() {
    wchar_t path[pathMax]{};
    Mapped db;
    if(!pluginPath(libraryName,path) || !db.open(path)) return false;
    const auto rva=address(db.bytes,db.length);
    const auto game=reinterpret_cast<const BYTE*>(GetModuleHandleW(nullptr));
    const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(game+reinterpret_cast<const IMAGE_DOS_HEADER*>(game)->e_lfanew);
    if (!rva || rva>nt->OptionalHeader.SizeOfImage-sizeof(uintptr_t)) return false;
    uiSlot=reinterpret_cast<uintptr_t>(game)+rva;
    return prepareStandaloneUI(db.bytes,db.length,reinterpret_cast<uintptr_t>(game),nt->OptionalHeader.SizeOfImage);
}
bool copyIn(uintptr_t ptr,void* out,size_t n) {
    SIZE_T got=0;
    return ptr>65535 && ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(ptr),out,n,&got) && got==n;
}
template<typename T> bool snapshot(uintptr_t ptr,T& val) { return copyIn(ptr,&val,sizeof(val)); }
#include "UiGuard.h"

bool gameplay() {
    if(frameworkOpen && frameworkOpen()) {
        if(diagnostics) message("Shortcut blocked: SFSE Menu Framework.");
        return false;
    }
    if(!sadBlock) return standaloneGameplay();
    const char* reason=sadBlock();
    if(reason && diagnostics) message("Shortcut blocked by SAD: %s.",reason);
    return reason==nullptr;
}

// Observe the real flag on the next game-thread poll. All activation paths,
// including the original hotkey and a stop outside the pad path, use this flag.
void syncState(bool mapped) {
    const uint8_t state=*reinterpret_cast<const volatile uint8_t*>(targetBase+activeFlag);
    const auto requested=lampFor(binding,mapped,enableLamp,state);
    if(diagnostics && (lastState!=state || requested!=lastDemand)) {
        message("Bullet Time=%s, mute LED=%s, route=%s.",state==0?"off":state==1?"on":"unknown",
                requested==Release?"unmanaged":requested==Steady?"on":"off",
                mapped?"SAD Edge":"companion INI");
    }
    if(requested!=Release || lastDemand!=Release) {
        if(sadLamp) sadLamp(requested);
        else requestUsbLamp(requested);
    }
    lastState=state;
    lastDemand=requested;
}
bool focused() {
    DWORD pid=0;
    HWND window=GetForegroundWindow();
    if(!window || !GetWindowThreadProcessId(window,&pid)) return false;
    return pid==GetCurrentProcessId() && !(GetKeyState(VK_MENU)&0x8000);
}

// No global key events. Mouse/keyboard reads during binding capture pass through.
// Only Spacetime's ordinary per-frame poll may see one additional down sample.
__declspec(noinline) SHORT WINAPI poll(int vk) {
    const auto caller=reinterpret_cast<uintptr_t>(CALLER())-targetBase;
    const SHORT real=original(vk);
    if(caller!=pollReturn) {
        // During binding capture the same function may run 500+ times per
        // frame. Drain pending actions once per scan, never feed it input.
        if(isCapture(caller)) {
            route.local.block();
            if(vk==1) {
                if(registered) (void)takeEdge(actionId);
                syncState(registered && mappedEdge(actionId)!=0);
            }
        }
        return real;
    }
    const bool edgePress=registered && takeEdge(actionId)!=0;
    const bool mapped=registered && mappedEdge(actionId)!=0;
    if(route.update(mapped) && diagnostics)
        message("Shortcut owner: %s.",mapped?"SAD Edge":"companion INI");
    syncState(mapped);
    const auto s=sample();
    const auto now=GetTickCount64();
    const bool physical=(real&0x8000)!=0;
    bool eligible=focused();
    if(eligible && !physical && route.candidate(binding,s,edgePress)) eligible=gameplay();
    if(!route.submit(binding,s,now,vk,eligible,physical,edgePress)) return real;
    if(diagnostics) message("Shortcut delivered to Spacetime via %s.",mapped?"SAD Edge":"companion INI");
    return SHORT(static_cast<unsigned short>(real)|0x8000u);
}

void install() {
    HMODULE target=GetModuleHandleW(targetName);
    if(!target) {message("Inactive: BulletTimeNative.dll is missing."); return;}
    if(!verified(target)) {message("Inactive: Spacetime DLL differs from the reviewed 1.3.0 release.");return;}
    const auto sad=GetModuleHandleW(L"StarfieldDualSense.dll");
    sadBlock=imported<QueryBlock>(sad,"SAD_CompanionGameplayBlockV1");
    sadLamp=imported<SetLamp>(sad,"SAD_SetCompanionMuteLedV1");
    if(!sadBlock && !resolveUI()) {
        message("Inactive: native UI unavailable. Check versionlib-1-16-244-0.bin.");
        return;
    }
    message("Menu checks: %s. Mute indicator: %s.",sadBlock?"SAD":"standalone",
            !enableLamp || binding.all!=Mute?"unmanaged":sadLamp?"SAD USB and Bluetooth":"USB only (Bluetooth requires SAD bridge)");
    if(auto f=GetModuleHandleW(L"SFSEMenuFramework.dll"))
        frameworkOpen=imported<BlockFn>(f,"IsAnyBlockingWindowOpened");
    targetBase=reinterpret_cast<uintptr_t>(target);
    auto slot=reinterpret_cast<void* volatile*>(targetBase+slotRva);
    original=imported<KeyFn>(GetModuleHandleW(L"user32.dll"),"GetAsyncKeyState");
    if(!original || *slot!=reinterpret_cast<void*>(original)) {
        message("Inactive: another component owns Spacetime's key query."); return;
    }
    HMODULE pin=nullptr;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                          reinterpret_cast<LPCWSTR>(&logName),&pin)) {message("Inactive: module unavailable.");return;}
    DWORD old=0,ignored=0;
    if(!VirtualProtect(const_cast<void**>(slot),sizeof(void*),PAGE_READWRITE,&old)) {
        message("Inactive: cannot access the private key query.");return;
    }
    auto prior=InterlockedCompareExchangePointer(slot,reinterpret_cast<void*>(&poll),reinterpret_cast<void*>(original));
    bool restored=VirtualProtect(const_cast<void**>(slot),sizeof(void*),old,&ignored)!=0;
    if(!restored) {
        InterlockedCompareExchangePointer(slot,reinterpret_cast<void*>(original),reinterpret_cast<void*>(&poll));
        VirtualProtect(const_cast<void**>(slot),sizeof(void*),old,&ignored);
        message("Inactive: could not restore protection on the import page."); return;
    }
    if(prior!=reinterpret_cast<void*>(original)) { message("Inactive: key query changed.");return; }
    if(!startReader()) {
        if(VirtualProtect(const_cast<void**>(slot),sizeof(void*),PAGE_READWRITE,&old)) {
            InterlockedCompareExchangePointer(slot,reinterpret_cast<void*>(original),reinterpret_cast<void*>(&poll));
            VirtualProtect(const_cast<void**>(slot),sizeof(void*),old,&ignored);
        }
        message("Inactive: unable to start input reader. Keyboard remains available.");return;
    }
    if(offerAction && sad) {
        auto reg=imported<RegisterAction>(sad,"SAD_RegisterEdgeActionV1");
        mappedEdge=imported<QueryAction>(sad,"SAD_IsEdgeActionMappedV1");
        takeEdge=imported<QueryAction>(sad,"SAD_TakeEdgeActionV1");
        registered=reg && mappedEdge && takeEdge &&
                   reg(actionId,"Spacetime","Toggle Bullet Time")==1;
    }
    message("SAD Edge: %s.",registered?"registered Spacetime / Toggle Bullet Time":
                !offerAction?"registration disabled":sad?"bridge unavailable":"SAD not present");
    message("Ready for Spacetime 1.3.0. Framework menu detection=%s.",frameworkOpen?"yes":"unavailable");
}
struct SetupTask {
    virtual void Run() { install(); }
    virtual void Destroy() {} // Static storage, queued once after plugin loading.
};
SetupTask setup;
}
}
extern "C" __declspec(dllexport) const spacetime::VersionInfo SFSEPlugin_Version={
    1,0x01000010u,"Spacetime_DualSenseCompatibility","VexenDeimos",0,0,{spacetime::gameVersion},0,0,0
};
extern "C" __declspec(dllexport) bool SFSEPlugin_Load(const spacetime::SFSE* sfse) {
    using namespace spacetime;
    beginLog();
    message("Spacetime DualSense Compatibility v1.0.1");
    if(!sfse || !sfse->query || sfse->runtime!=gameVersion) { message("Unsupported Starfield runtime.");return false; }
    if(!readConfig()) {message("Inactive: invalid Shortcut or HoldMilliseconds in companion INI.");return true;}
    auto tasks=static_cast<TaskAPI*>(sfse->query(4));
    if(!tasks || !tasks->add) { message("SFSE Task API missing.");return false; }
    tasks->add(&setup);
    return true;
}
