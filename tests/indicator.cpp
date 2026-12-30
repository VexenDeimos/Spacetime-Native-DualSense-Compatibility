#include "../src/SpacetimeState.h"
#include <stdio.h>
#include <initializer_list>

using namespace spacetime;
int main() {
    int n=0;
#define VERIFY(expr) do {++n; if(!(expr)) {fprintf(stderr,"Test failed at line %d: %s\n",__LINE__,#expr); return 1;}} while(false)
    Binding mute{Mute,Mute,0}, other{R3,R3,0}, combo{Mute|R3,R3,0};
    VERIFY(lampFor(mute,false,true,0)==Off);
    VERIFY(lampFor(mute,false,true,1)==Steady);
    VERIFY(lampFor(mute,false,false,1)==Release);
    VERIFY(lampFor(mute,false,true,2)==Release);
    VERIFY(lampFor(mute,true,true,0)==Off);
    VERIFY(lampFor(mute,true,true,1)==Off);
    VERIFY(lampFor(mute,true,true,2)==Off);
    VERIFY(lampFor(mute,true,false,1)==Release);
    VERIFY(lampFor(other,true,true,1)==Release);
    VERIFY(lampFor(combo,true,true,0)==Release);
    VERIFY(lampFor(other,false,true,1)==Release);
    VERIFY(lampFor(combo,false,true,1)==Release);
    uint8_t wx[]={0x88,0x05,0x8c,0xb1,0x0a,0x00};
    uint8_t rx[]={0x44,0x38,0x3d,0xf5,0xaf,0x0a,0x00};
    VERIFY(matchesActiveFlag(wx,rx));
    wx[2]++; VERIFY(!matchesActiveFlag(wx,rx));
    wx[2]--; rx[0]=0; VERIFY(!matchesActiveFlag(wx,rx));
    for (unsigned len:{48u,64u}) {
        uint8_t bytes[64];
        for(auto lamp:{Off,Steady}) {
            memset(bytes,0xcc,sizeof(bytes));
            VERIFY(usbIndicator(bytes,len,lamp));
            bool clean=true;
            for (unsigned i=0;i<64;++i)
                clean &= bytes[i]==(i>=len ? 0xcc : i==0 ? 2 : i==2 ? 1 : i==9 && lamp==Steady ? 1 : 0);
            VERIFY(clean);
        }
        VERIFY(!usbIndicator(bytes,len,Release));
        VERIFY(!usbIndicator(bytes,78,Steady));
        VERIFY(!usbIndicator(nullptr,len,Off));
    }
    UsbLampState lamp;
    VERIFY(lamp.desired(Release,false,0)==Release);
    VERIFY(lamp.desired(Off,false,10)==Off);
    lamp.applied=Off;
    VERIFY(lamp.desired(Off,true,20)==Release);
    VERIFY(lamp.desired(Steady,true,25)==Steady);
    lamp.applied=Steady;
    VERIFY(lamp.desired(Steady,false,50)==Release);
    VERIFY(lamp.desired(Steady,false,199)==Release);
    VERIFY(lamp.desired(Steady,false,200)==Steady);
    VERIFY(lamp.desired(Steady,false,201)==Release);
    VERIFY(lamp.desired(Release,false,210)==Off);
    lamp.applied=Off;
    VERIFY(lamp.desired(Release,false,211)==Release);
    VERIFY(lamp.desired(Release,true,230)==Release);
    VERIFY(lamp.desired(Release,false,432)==Release);
    for(const auto wire:{Wire::USB,Wire::Bluetooth}) {
        Route r;
        unsigned t=0;
        const auto tick=[&](Mask buttons,bool edge=false,bool allowed=true,bool physical=false) {
            t+=12;
            return r.submit(mute,{buttons,1,t,wire},t,6,allowed,physical,edge);
        };
        VERIFY(!tick(0));
        VERIFY(tick(Mute));
        VERIFY(!tick(Mute));
        VERIFY(!tick(0));
        VERIFY(lampFor(mute,r.takeover,true,1)==Steady);
        VERIFY(r.update(true));
        VERIFY(lampFor(mute,r.takeover,true,1)==Off);
        VERIFY(!r.update(true));
        VERIFY(!tick(Mute));
        VERIFY(tick(Mute,true));
        VERIFY(!tick(Mute));
        VERIFY(!tick(0,true,false));
        VERIFY(!tick(0));
        VERIFY(!tick(0,true,true,true));
        VERIFY(tick(0,true));
        VERIFY(lampFor(mute,r.takeover,true,0)==Off);
        VERIFY(r.update(false));
        VERIFY(lampFor(mute,r.takeover,true,0)==Off);
        VERIFY(lampFor(mute,r.takeover,true,1)==Steady);
        VERIFY(!tick(Mute,true));
        VERIFY(!tick(0));
        VERIFY(tick(Mute));
        VERIFY(!tick(0));
        VERIFY(!tick(Mute,false,false));
        VERIFY(!tick(Mute));
        VERIFY(!tick(0));
        VERIFY(tick(Mute));
    }
    printf("PASS: %d lamp and mapping checks\n",n);
}
