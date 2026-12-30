#pragma once
#include "Controls.h"

namespace spacetime {
// The supplied 1.3.0 build reads and writes this single active byte in
// ToggleTask::Run. Never set it. Check both references before observing it.
constexpr uintptr_t activeFlag=0xb3228;
constexpr uintptr_t activeWrite=0x8096;
constexpr uintptr_t activeRead=0x822c;

inline bool refersToActive(const uint8_t* data,uintptr_t site,size_t size) {
    int32_t rel=0;
    memcpy(&rel,data+size-4,4);
    return intptr_t(site+size)+rel==intptr_t(activeFlag);
}
inline bool matchesActiveFlag(const uint8_t* store,const uint8_t* read) {
    return store[0]==0x88 && store[1]==0x05 && refersToActive(store,activeWrite,6) &&
           read[0]==0x44 && read[1]==0x38 && read[2]==0x3d && refersToActive(read,activeRead,7);
}

enum Lamp : unsigned { Release=0, Off=1, Steady=2 };
inline Lamp lampFor(const Binding& b,bool edgeMapped,bool enabled,uint8_t active) {
    if(!enabled || b.all!=Mute) return Release;
    // Releasing ownership lets native USB reports turn the light back on.
    // While Edge replaces Mute, renew Off regardless of Bullet Time state.
    if(edgeMapped) return Off;
    if(active>1) return Release;
    return active?Steady:Off;
}

// One effective shortcut. A route change cancels an in-flight hold. A button
// held when its route returns must first be released. SAD sends press edges.
struct Route {
    Gesture local{};
    bool takeover{};
    bool update(bool mapped) {
        if(mapped==takeover) return false;
        takeover=mapped;
        local.block();
        return true;
    }
    bool candidate(const Binding& b,const Sample& sample,bool edgePress) const {
        return takeover?edgePress:local.candidate(b,sample);
    }
    bool submit(const Binding& b,const Sample& sample,uint64_t now,int key,
                bool allowed,bool physical,bool edgePress) {
        if(takeover) return allowed && !physical && edgePress;
        return local.step(b,sample,now,key,allowed,physical);
    }
};

// An unmanaged controller receives no writes. A single off command clears
// any on state we issued before relinquishing ownership.
struct UsbLampState {
    Lamp applied{Release};
    uint64_t resync{};
    bool lastButton{};
    Lamp desired(Lamp command,bool pressed,uint64_t now) {
        if (command==Release) {
            resync=0;
            lastButton=pressed;
            if(applied==Steady) return Off;
            applied=Release;
            return Release;
        }
        // Windows can toggle its own mute indicator after seeing the button.
        if(pressed!=lastButton) resync=now+150;
        lastButton=pressed;
        const bool force=resync && now>=resync;
        if(force) resync=0;
        return command!=applied || force ? command : Release;
    }
};
inline bool usbIndicator(uint8_t* packet,size_t len,Lamp lamp) {
    if(!packet || (len!=48 && len!=64) || (lamp!=Steady && lamp!=Off)) return false;
    memset(packet,0,len);
    packet[0]=2;
    packet[2]=1; // valid_flag1 bit 0 controls the mute LED alone.
    packet[9]=lamp==Steady?1:0;
    return true;
}
}
