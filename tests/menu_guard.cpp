// Native UI contract tests. The virtual image is simulated, never called.
#include "../src/Menus.h"
#include <stdio.h>
#include <stdarg.h>

namespace {
using namespace spacetime;
constexpr uintptr_t gameBase=0x140000000ULL;
constexpr uintptr_t fakeUi=0x200000000ULL;
constexpr unsigned MEM_COMMIT=0x1000,MEM_IMAGE=0x1000000;
constexpr unsigned PAGE_NOACCESS=1,PAGE_READONLY=2,PAGE_READWRITE=4,PAGE_WRITECOPY=8,
                   PAGE_EXECUTE=16,PAGE_EXECUTE_READ=32,PAGE_EXECUTE_READWRITE=64,
                   PAGE_EXECUTE_WRITECOPY=128,PAGE_GUARD=256;
struct MEMORY_BASIC_INFORMATION {
    void* AllocationBase;
    unsigned Type,State,Protect;
};
uintptr_t uiSlot=gameBase+0x2000;
bool readable=true,diagnostics=true;
char logLine[256]{};
void message(const char* fmt,...) {
    va_list args; va_start(args,fmt);
    vsnprintf(logLine,sizeof(logLine),fmt,args);
    va_end(args);
}
size_t VirtualQuery(const void* where,MEMORY_BASIC_INFORMATION* out,size_t n) {
    const auto ptr=reinterpret_cast<uintptr_t>(where);
    *out={reinterpret_cast<void*>(gameBase),MEM_IMAGE,MEM_COMMIT,
          ptr>=gameBase+0x3000 ? PAGE_EXECUTE_READ:PAGE_READWRITE};
    return n;
}
bool snapshot(uintptr_t where,uintptr_t& value) {
    if(!readable || where!=uiSlot) return false;
    value=fakeUi;
    return true;
}
bool snapshot(uintptr_t where,uint8_t& value) {value=0;return where==fakeUi;}
#include "../src/UiGuard.h"

const char* openHud="HUDMenu";
const char* openOther=nullptr;
const char* badName=nullptr;
int live=0;
bool contract=true;
void getName(void*& dst,const char* name,bool caseSensitive) {
    if(dst || caseSensitive || live) contract=false;
    if(badName && equal(name,badName)) return;
    dst=const_cast<char*>(name);
    ++live;
}
void releaseName(void*& entry) {
    if(!entry || live!=1) contract=false;
    entry=nullptr;
    --live;
}
bool isOpen(const void* ui,const NativeMenus::Key& key) {
    if(reinterpret_cast<uintptr_t>(ui)!=fakeUi || !key.entry || live!=1) contract=false;
    const auto* value=static_cast<const char*>(key.entry);
    return (openHud && equal(value,openHud)) || (openOther && equal(value,openOther));
}
}

int main() {
    using namespace spacetime;
    int n=0;
#define CHECK_UI(expr) do {++n; if(!(expr) || !contract || live) { fprintf(stderr,"UI check failed: %d, %s\n",__LINE__,#expr); return 1; }} while(false)
    static uint32_t db[24+uiInternId+1]{};
    db[0]=5; db[1]=1; db[2]=16; db[3]=244; db[21]=8; db[23]=uiInternId+1;
    db[24+uiId]=0x2000;
    db[24+uiIsOpenId]=0x3000;
    db[24+uiInternId]=0x4000;
    db[24+uiReleaseId]=0x5000;
    const auto* bytes=reinterpret_cast<const uint8_t*>(db);
    CHECK_UI(address(bytes,sizeof(db))==0x2000);
    CHECK_UI(prepareStandaloneUI(bytes,sizeof(db),gameBase,0x6000));
    CHECK_UI(!prepareStandaloneUI(bytes,sizeof(db)-4,gameBase,0x6000));
    CHECK_UI(!prepareStandaloneUI(bytes,sizeof(db),gameBase,0x5000));
    db[24+uiReleaseId]=0x2000;
    CHECK_UI(!prepareStandaloneUI(bytes,sizeof(db),gameBase,0x6000));
    db[24+uiReleaseId]=0x3000;
    CHECK_UI(!prepareStandaloneUI(bytes,sizeof(db),gameBase,0x6000));
    CHECK_UI(!standaloneGameplay());
    standaloneMenus={getName,releaseName,isOpen};
    CHECK_UI(standaloneGameplay());
    for(const char* denied:Menus::deny) {
        openOther=denied;
        CHECK_UI(!standaloneGameplay() && strstr(logLine,denied));
    }
    openOther=nullptr;
    openHud="SpaceshipHudMenu";
    CHECK_UI(standaloneGameplay());
    openHud=nullptr;
    CHECK_UI(!standaloneGameplay() && strstr(logLine,"no gameplay HUD"));
    openHud="HUDMenu";
    badName="DataMenu";
    CHECK_UI(!standaloneGameplay() && strstr(logLine,"lookup failed"));
    badName=nullptr;
    readable=false;
    CHECK_UI(!standaloneGameplay() && strstr(logLine,"singleton unavailable"));
    readable=true;
    CHECK_UI(standaloneGameplay());

    // A declined press cannot reappear on menu close until release and repress.
    Binding b{Mute,Mute,0};
    Gesture g;
    CHECK_UI(!g.step(b,{0,1,10,Wire::USB},10,6,standaloneGameplay(),false));
    openOther="DataMenu";
    CHECK_UI(!g.step(b,{Mute,1,20,Wire::USB},20,6,standaloneGameplay(),false));
    openOther=nullptr;
    CHECK_UI(!g.step(b,{Mute,1,30,Wire::USB},30,6,standaloneGameplay(),false));
    CHECK_UI(!g.step(b,{0,1,40,Wire::USB},40,6,standaloneGameplay(),false));
    CHECK_UI(g.step(b,{Mute,1,50,Wire::USB},50,6,standaloneGameplay(),false));
    printf("PASS: %d UI guard checks\n",n);
}
