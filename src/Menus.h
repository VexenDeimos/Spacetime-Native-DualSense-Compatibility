#pragma once
#include "Controls.h"

namespace spacetime {
// Starfield 1.16.244.0 Address Library IDs, checked against CommonLibSF RE/IDs.h.
constexpr uint32_t uiId=937580;
constexpr uint32_t uiIsOpenId=130475;
constexpr uint32_t uiInternId=1186742;
constexpr uint32_t uiReleaseId=139340;
struct Reader {
    const uint8_t* data;
    size_t left;
    bool valid=true;
    uint64_t read(size_t n) {
        if (!valid || n>left || n>8) {valid=false; return 0;}
        uint64_t value=0; memcpy(&value,data,n); data+=n; left-=n; return value;
    }
    uint64_t next(uint64_t prev, unsigned form) {
        switch (form) {
        case 0: return read(8);
        case 1: return prev+1;
        case 2: return prev+read(1);
        case 3: return prev-read(1);
        case 4: return prev+read(2);
        case 5: return prev-read(2);
        case 6: return read(2);
        case 7: return read(4);
        default: valid=false; return 0;
        }
    }
};
inline uint32_t address(const uint8_t* data,size_t n,uint32_t wanted=uiId) {
    if (!data || n<20) return 0;
    Reader r{data,n};
    auto format=r.read(4);
    if (r.read(4)!=1 || r.read(4)!=16 || r.read(4)!=244 || r.read(4)!=0) return 0;
    if (format==5) {
        if (n<96) return 0;
        Reader meta{data+84,n-84};
        if (meta.read(4)!=8) return 0;
        meta.read(4);
        auto count=meta.read(4);
        if (count>meta.left/4 || wanted>=count) return 0;
        uint32_t result=0; memcpy(&result,meta.data+size_t(wanted)*4,4); return result;
    }
    if (format!=1 && format!=2) return 0;
    size_t len=size_t(r.read(4));
    if (!r.valid || len>r.left || len>255) return 0;
    r.data+=len; r.left-=len;
    if (r.read(4)!=8) return 0;
    auto count=r.read(4);
    if (!r.valid || count>r.left) return 0;
    uint64_t id=0,off=0;
    while(count--) {
        const unsigned tag=unsigned(r.read(1));
        const unsigned scale=(tag&0x80)?8:1;
        id=r.next(id,tag&15);
        off=r.next(off/scale,(tag>>4)&7)*scale;
        if (!r.valid || id>UINT32_MAX || off>UINT32_MAX) return 0;
        if (id==wanted) return uint32_t(off);
    }
    return 0;
}
struct Menus {
    bool hud{}, blocked{};
    inline static constexpr const char* deny[]={
            "MainMenu","DataMenu","InventoryMenu","PauseMenu","LoadingMenu",
            "GalaxyStarMapMenu","StarMapMenu","MonocleMenu","DialogueMenu","DataSlateMenu",
            "CursorMenu","CharGenMenu","ContainerMenu","BarterMenu","WorkshopMenu",
            "ShipBuilderMenu","PhotoModeMenu","FavoritesMenu","LockpickingMenu","SecurityMenu",
            "MessageBoxMenu","TerminalMenu","PowerMenu","PowersMenu","SkillsMenu",
            "MissionMenu","MissionsMenu","ResearchMenu","CraftingMenu","SleepWaitMenu",
            "EndGameCreditsMenu","Console","ConsoleMenu","FaderMenu","SettingsMenu",
            "SaveLoadMenu","SystemMenu","MapMenu","SurfaceMapMenu","BookMenu","TradeMenu"
    };
    void observe(const char* n) {
        if (equal(n,"HUDMenu") || equal(n,"SpaceshipHudMenu")) hud=true;
        for (auto m:deny) if(equal(n,m)) { blocked=true; break; }
    }
    bool allowed() const { return hud && !blocked; }
};

// Win64 ABI of the CommonLibSF wrappers in RE/B/BSFixedString.h,
// RE/B/BSStringPool.h and RE/U/UI.h. BSFixedString<char,false> owns exactly
// one entry pointer. IsMenuOpen takes the address of that wrapper.
struct NativeMenus {
    struct Key { void* entry{}; };
    static_assert(sizeof(Key)==sizeof(void*));
    using Intern=void(*)(void*&,const char*,bool);
    using Release=void(*)(void*&);
    using IsOpen=bool(*)(const void*,const Key&);
    Intern intern{};
    Release release{};
    IsOpen isOpen{};

    // Each successful GetEntry must be paired with Release on the game thread.
    // Do not retain game-owned objects across a reset or process shutdown.
    enum class Result { Error, Closed, Open };
    Result query(const void* ui,const char* which) const {
        Key key;
        intern(key.entry,which,false);
        if(!key.entry) return Result::Error;
        const bool opened=isOpen(ui,key);
        release(key.entry);
        return opened?Result::Open:Result::Closed;
    }
    const char* blockReason(const void* ui) const {
        if(!ui) return "UI unavailable";
        if(!intern || !release || !isOpen) return "native UI helpers unavailable";
        for(const auto* which:Menus::deny) {
            const auto state=query(ui,which);
            if(state==Result::Error) return "menu name lookup failed";
            if(state==Result::Open) return which;
        }
        const auto hud=query(ui,"HUDMenu");
        if(hud==Result::Error) return "HUD name lookup failed";
        if(hud==Result::Open) return nullptr;
        const auto ship=query(ui,"SpaceshipHudMenu");
        if(ship==Result::Error) return "ship HUD name lookup failed";
        return ship==Result::Open?nullptr:"no gameplay HUD";
    }
};
}
