#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace spacetime {
using Mask = uint32_t;
enum Button : Mask {
    Square=1u<<4, Cross=1u<<5, Circle=1u<<6, Triangle=1u<<7,
    L1=1u<<8, R1=1u<<9, L2=1u<<10, R2=1u<<11, Create=1u<<12, Options=1u<<13,
    L3=1u<<14, R3=1u<<15, Touchpad=1u<<17, Mute=1u<<18,
    LeftFn=1u<<20, RightFn=1u<<21, LeftBack=1u<<22, RightBack=1u<<23,
    Up=1u<<24, Right=1u<<25, Down=1u<<26, Left=1u<<27
};
inline char lower(char c) { return c>='A' && c<='Z' ? char(c+32) : c; }
inline bool equal(const char* a, const char* b) {
    while (*a && lower(*a)==lower(*b)) { ++a; ++b; }
    return *a==*b;
}
inline Mask name(const char* s) {
    static constexpr struct { const char* key; Mask button; } names[] = {
        {"Square",Square},{"Cross",Cross},{"Circle",Circle},{"Triangle",Triangle},
        {"L1",L1},{"R1",R1},{"L2",L2},{"R2",R2},{"L3",L3},{"R3",R3},
        {"Mute",Mute},{"Mic",Mute},{"Touchpad",Touchpad},{"Options",Options},{"Create",Create},
        {"DpadUp",Up},{"DpadRight",Right},{"DpadDown",Down},{"DpadLeft",Left},
        {"LeftFn",LeftFn},{"RightFn",RightFn},{"LeftBack",LeftBack},{"RightBack",RightBack}
    };
    for (const auto& n:names) if (equal(s,n.key)) return n.button;
    return 0;
}
struct Binding {
    Mask all{}, trigger{};
    unsigned hold{};
};
inline bool parse(const char* s, unsigned ms, Binding& result) {
    if (!s || ms>3000) return false;
    Binding b{0,0,ms};
    for (unsigned count=0; count<3; ++count) {
        while (*s==' '||*s=='\t') ++s;
        char token[24]{}; unsigned pos=0;
        while (*s && *s!='+' && *s!=' ' && *s!='\t') {
            if (pos>=sizeof(token)-1) return false;
            token[pos++]=*s++;
        }
        while (*s==' '||*s=='\t') ++s;
        const auto key=name(token);
        if (!key || (b.all & key)) return false;
        if ((key & (Up|Right|Down|Left)) && (b.all & (Up|Right|Down|Left))) return false;
        b.all|=key; b.trigger=key;
        if (!*s) { result=b; return true; }
        if (*s++!='+') return false;
    }
    return false;
}
enum class Wire { Offline, USB, Bluetooth };
inline Wire decode(const uint8_t* report, size_t len, bool edge, Mask& out) {
    out=0;
    if (!report) return Wire::Offline;
    const bool usb=len==64 && report[0]==1, bt=len==78 && report[0]==0x31;
    if (!usb && !bt) return Wire::Offline;
    const auto p=report+(usb?1:2);
    static constexpr Mask hats[]={Up,Up|Right,Right,Right|Down,Down,Down|Left,Left,Left|Up,0};
    unsigned hat=p[7]&15;
    if (hat>8) return Wire::Offline;
    out=hats[hat] | Mask(p[7]&0xf0) | (Mask(p[8])<<8) | (Mask(p[9]&(edge?0xf6:6))<<16);
    return usb ? Wire::USB : Wire::Bluetooth;
}
struct Sample { Mask buttons{}; unsigned generation{}; uint64_t stamp{}; Wire wire{}; };

// Polled only by Spacetime's game-thread hotkey check. A blocked, stale or
// interrupted gesture cannot turn into a press on the next eligible frame.
class Gesture {
    unsigned generation_{};
    int key_{};
    uint64_t last_{}, start_{};
    bool armed_{}, timing_{};
public:
    void block() { armed_=timing_=false; }
    bool candidate(const Binding& b, const Sample& s) const {
        return armed_ && s.wire!=Wire::Offline && (s.buttons&b.all)==b.all;
    }
    bool step(const Binding& b, Sample s, uint64_t now, int vk, bool allowed, bool physical) {
        bool changed = key_!=vk || generation_!=s.generation || now-last_>250;
        last_=now; generation_=s.generation; key_=vk;
        if (changed) block();
        if (!allowed || physical || s.wire==Wire::Offline || now<s.stamp || now-s.stamp>100) {
            block();
            return false;
        }
        if (!(s.buttons & b.trigger)) {
            armed_=true; timing_=false;
            return false;
        }
        if ((s.buttons & b.all)!=b.all) { block(); return false; }
        if (!armed_) return false;
        if (!timing_) { timing_=true; start_=now; }
        if (now-start_<b.hold) return false;
        block();
        return true;
    }
};
constexpr uintptr_t pollReturn=0x7ff2;
constexpr uintptr_t slotRva=0x78918;
constexpr uintptr_t pollRva=0x7fe6;
constexpr uintptr_t captureReturns[]{0x7f09,0x7f4d,0x7f8f,0x7fd2};
inline bool isCapture(uintptr_t caller) {
    for (auto r:captureReturns) if (caller==r) return true;
    return false;
}
}
