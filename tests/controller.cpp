#include "../src/Controls.h"
#include "../src/Menus.h"
#include <initializer_list>
#include <stdio.h>
#include <stdlib.h>
using namespace spacetime;
static int checks=0;
#define CHECK(expression) do { ++checks; if (!(expression)) {fprintf(stderr,"Failed line %d: %s\n",__LINE__,#expression); return 1;} } while (false)
int main() {
    Binding b{};
    CHECK(parse("Mute",0,b) && b.all==Mute && b.trigger==Mute);
    CHECK(parse(" L2 + r3 ",500,b) && b.all==(L2|R3) && b.trigger==R3 && b.hold==500);
    CHECK(parse("L1+L2+RightBack",0,b));
    for(auto invalid:{"","R2+","R2+R2","L1+R3+Mute+Cross","PS","XBox","DpadLeft+DpadRight","R3 L2","Circle++Square","+"}) {
        CHECK(!parse(invalid,0,b));
    }
    CHECK(!parse("Touchpad",3001,b));
    uint8_t usb[64]{1},bt[78]{0x31};
    Mask m=0;
    usb[8]=8; usb[10]=4;
    CHECK(decode(usb,64,false,m)==Wire::USB && m==Mute);
    bt[9]=8; bt[11]=4;
    CHECK(decode(bt,78,true,m)==Wire::Bluetooth && m==Mute);
    bt[11]=0x80; bt[10]=0x84;
    CHECK(decode(bt,78,true,m)==Wire::Bluetooth && m==(RightBack|R3|L2));
    CHECK(decode(bt,78,false,m)==Wire::Bluetooth && m==(R3|L2));
    usb[8]=0x21; usb[9]=0x81; usb[10]=2;
    CHECK(decode(usb,64,true,m)==Wire::USB && m==(Cross|Up|Right|L1|R3|Touchpad));
    CHECK(decode(bt,64,false,m)==Wire::Offline && m==0);
    CHECK(decode(usb,10,true,m)==Wire::Offline);
    bt[9]=15;
    CHECK(decode(bt,78,false,m)==Wire::Offline);
    for(bool wireless:{false,true}) {
        Gesture g{};
        CHECK(parse("Mute",0,b));
        uint64_t t=1000;
        unsigned session=1;
        auto tick=[&](Mask held,bool allow=true,bool physical=false,int key=6,unsigned age=0) {
            t+=16;
            return g.step(b,{held,session,t-age,wireless?Wire::Bluetooth:Wire::USB},t,key,allow,physical);
        };
        CHECK(!tick(Mute)); // Already down on attach
        CHECK(!tick(0));
        CHECK(tick(Mute));
        bool repeated=false;
        for(int i=0;i<315;++i) repeated |= tick(Mute);
        CHECK(!repeated);
        CHECK(!tick(0) && tick(Mute)); // fresh press
        CHECK(!tick(0) && !tick(Mute,false) && !tick(Mute,true)); // menu / focus
        CHECK(!tick(0) && !tick(Mute,true,true) && !tick(Mute));
        CHECK(!tick(0)); g.block(); // Capture
        CHECK(!tick(Mute) && !tick(0) && !tick(Mute,true,false,84));
        CHECK(!tick(0,true,false,84) && tick(Mute,true,false,84));
        CHECK(!tick(0)); ++session;
        CHECK(!tick(Mute) && !tick(0) && tick(Mute));
        CHECK(!tick(0) && !tick(Mute,true,false,6,105) && !tick(Mute));
        CHECK(!tick(0)); t+=400; CHECK(!tick(Mute));
        CHECK(!tick(0) && tick(Mute));
        CHECK(parse("L2+R3",0,b));
        CHECK(!tick(0) && !tick(R3) && !tick(L2|R3));
        CHECK(!tick(L2) && tick(L2|R3));
        CHECK(!tick(R3) && !tick(L2|R3) && !tick(L2) && tick(L2|R3));
        CHECK(parse("Touchpad",32,b));
        CHECK(!tick(0) && !tick(Touchpad) && !tick(Touchpad) && tick(Touchpad) && !tick(Touchpad));
        CHECK(!tick(0) && !tick(Touchpad,false) && !tick(Touchpad) && !tick(Touchpad) && !tick(Touchpad));
        CHECK(!tick(0) && !tick(Touchpad) && !tick(Touchpad,false) && !tick(Touchpad));
    }
    CHECK(!isCapture(pollReturn));
    for(auto a:captureReturns) CHECK(isCapture(a));
    Menus ui;
    CHECK(!ui.allowed());
    ui.observe("HUDMenu"); CHECK(ui.allowed());
    ui.observe("DataMenu"); CHECK(!ui.allowed());
    ui={}; ui.observe("SpaceshipHUDMenu"); CHECK(ui.allowed());
    ui.observe("InventoryMenu"); CHECK(!ui.allowed());
    ui={};ui.observe("MainMenu");ui.observe("HUDMenu");CHECK(!ui.allowed());
    uint32_t version5[27]{}; version5[0]=5; version5[1]=1;version5[2]=16;version5[3]=244;
    version5[21]=8;version5[23]=3;version5[26]=0x1234;
    auto bytes=reinterpret_cast<const uint8_t*>(version5);
    CHECK(address(bytes,sizeof(version5),2)==0x1234);
    CHECK(!address(bytes,sizeof(version5),3));
    CHECK(!address(bytes,sizeof(version5)-1,2));
    version5[3]=233; CHECK(!address(bytes,sizeof(version5),2));
    uint8_t db[64]={2};
    db[4]=1;db[8]=16;db[12]=244;db[24]=8;db[28]=2;
    db[32]=0x66;db[33]=10;db[35]=80;db[37]=0x91;
    CHECK(address(db,38,10)==80);
    CHECK(address(db,38,11)==88);
    CHECK(!address(db,37,11));
    CHECK(!address(db,38,100));
    printf("PASS: %d offline checks\n",checks);
}
