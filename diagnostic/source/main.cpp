#include <switch.h>
#include <algorithm>
#include <cstdio>
#include "core.hpp"

int main(int,char**) {
    consoleInit(nullptr);
    padConfigureInput(1,HidNpadStyleSet_NpadStandard);
    PadState pad; padInitializeDefault(&pad);
    hidInitializeTouchScreen();
    tpnx::Engine engine; tpnx::Config config; config.enabled=1;
    std::printf("\x1b[2J\x1b[2;3HTouchpadNX - touchscreen diagnostic 0.3.2");
    std::printf("\x1b[4;3HSwipe inside the box at the lower right.");
    std::printf("\x1b[5;3HA: change mode   X: reset   B / +: exit");
    std::printf("\x1b[7;3HNo controller injection in this diagnostic.");
    const int left=static_cast<int>(config.x/16)+1, top=static_cast<int>(config.y/16)+1;
    const int right=std::min(79,static_cast<int>((config.x+config.width)/16));
    const int bottom=std::min(44,static_cast<int>((config.y+config.height)/16));
    for(int row=top;row<=bottom;++row) for(int col=left;col<=right;++col)
        if(row==top || row==bottom || col==left || col==right) std::printf("\x1b[%d;%dH\x1b[32m#\x1b[0m",row,col);
    while(appletMainLoop()) {
        padUpdate(&pad);
        auto down=padGetButtonsDown(&pad);
        if(down&(HidNpadButton_B|HidNpadButton_Plus)) break;
        if(down&HidNpadButton_A) { config.mode=config.mode==tpnx::Mode::Trackpad?tpnx::Mode::VirtualStick:tpnx::Mode::Trackpad; engine.reset(); }
        if(down&HidNpadButton_X) engine.reset();
        HidTouchScreenState touch{};
        hidGetTouchScreenStates(&touch,1);
        tpnx::Frame frame;
        frame.sample=touch.sampling_number; frame.time_us=armTicksToNs(armGetSystemTick())/1000;
        frame.ads=(padGetButtons(&pad)&HidNpadButton_ZL)!=0;
        frame.count=std::clamp(touch.count,0,16);
        for(uint32_t i=0;i<frame.count;++i) frame.touches[i]={touch.touches[i].finger_id,static_cast<float>(touch.touches[i].x),static_cast<float>(touch.touches[i].y)};
        auto out=engine.update(frame,config);
        std::printf("\x1b[10;3HMode: %-16s",config.mode==tpnx::Mode::Trackpad?"Trackpad":"Virtual Stick");
        std::printf("\x1b[12;3HX: %+7.3f    Y: %+7.3f   R3: %u    ",static_cast<double>(out.x),static_cast<double>(out.y),out.buttons?1:0);
        std::printf("\x1b[14;3HTouch: %u    Captured: %u    ",frame.count,out.consumed_count);
        std::printf("\x1b[16;3H%-65s",config.mode==tpnx::Mode::Trackpad ? "Stop / lift: both output axes must return to zero." : "Hold away from start: output stays deflected; lift resets it.");
        consoleUpdate(nullptr);
    }
    consoleExit(nullptr);
    return 0;
}
