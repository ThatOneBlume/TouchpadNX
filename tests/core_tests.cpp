#include "core.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

static int checks=0;
#define CHECK(x) do { ++checks; if(!(x)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); std::exit(1); } } while(0)
using namespace tpnx;
struct Rig {
    Engine e; Config c; Frame f;
    Rig() { c.enabled=1; c.smoothing_ms=0; c.motion_deadzone=0; c.acceleration=0; c.sensitivity_x=c.sensitivity_y=1; tick(); }
    Output tick(uint64_t us=10000) { ++f.sample; f.time_us+=us; return e.update(f,c); }
    Output touch(float x,float y,uint32_t id=7,uint64_t us=10000) { f.count=1; f.touches[0]={id,x,y}; return tick(us); }
    Output up() { f.count=0; return tick(); }
};
int main() {
    CHECK(valid(Config{}));
    Config bad; bad.width=2000; CHECK(!valid(bad));
    bad=Config{}; bad.sensitivity_x=std::numeric_limits<float>::quiet_NaN(); CHECK(!valid(bad));
    bad=Config{}; bad.target_slot=1; CHECK(!valid(bad));
    bad=Config{}; bad.visual_opacity=101; CHECK(!valid(bad));
    bad=Config{}; bad.visual_color=VisualColor::Count; CHECK(!valid(bad));
    {
        Config source; source.sensitivity_x=2.25f; source.visual_opacity=70; source.visual_color=VisualColor::Red;
        Config decoded; CHECK(decode_config(decoded,&source,sizeof(source)));
        CHECK(decoded.sensitivity_x==2.25f && decoded.visual_opacity==70 && decoded.visual_color==VisualColor::Red);
        source.version=2;
        CHECK(decode_config(decoded,&source,LegacyConfigV2Size));
        CHECK(decoded.version==ProtocolVersion && decoded.sensitivity_x==2.25f);
        CHECK(decoded.visual_opacity==25 && decoded.visual_color==VisualColor::Cyan);
        source.version=1; CHECK(!decode_config(decoded,&source,LegacyConfigV2Size));
        source.version=ProtocolVersion; CHECK(!decode_config(decoded,&source,sizeof(source)-1));
    }
    {
        Rig r; auto o=r.touch(900,500); CHECK(o.x==0 && o.y==0 && o.touching);
        o=r.touch(909,500); CHECK(std::abs(o.x-1)<0.001f); CHECK(o.y==0); CHECK(o.consumes(7));
        CHECK(r.touch(909,500).x==0); CHECK(r.up().x==0); CHECK(r.up().buttons==0);
    }
    {
        Rig r; r.c.smoothing_ms=50; r.touch(900,500); CHECK(r.touch(909,500).x>0);
        CHECK(r.touch(909,500).x>0); CHECK(r.tick(60000).x==0); CHECK(r.up().x==0);
    }
    {
        Rig r; r.c.smoothing_ms=24; r.touch(900,500,7,8000);
        const auto moving=r.touch(901,500,7,8000).x;
        const auto quantized=r.touch(901,500,7,8000).x;
        CHECK(moving>0); CHECK(quantized>0); CHECK(std::abs(quantized-moving)<0.001f);
        CHECK(r.up().x==0);
    }
    {
        Rig a,b; a.touch(900,500); b.touch(900,500);
        auto x=a.touch(902,500,7,5000).x; auto y=b.touch(904,500,7,10000).x;
        CHECK(std::abs(x-y)<0.001f);
    }
    {
        Rig r; r.touch(900,500); r.f.ads=true; CHECK(std::abs(r.touch(904.5f,500).x-0.25f)<0.001f);
        r.f.ads=false; CHECK(r.touch(904.5f,505).y<0);
    }
    {
        Rig r; r.touch(20,20); CHECK(r.touch(900,500).x==0); CHECK(!r.touch(905,500).consumes(7));
        r.up(); CHECK(r.touch(900,500).touching); CHECK(r.touch(700,500).consumes(7));
    }
    {
        Rig r; r.touch(900,500); r.f.count=2; r.f.touches[1]={8,10,20};
        auto o=r.tick(); CHECK(o.consumes(7)); CHECK(!o.consumes(8));
        o=r.touch(950,500,8); CHECK(!o.touching); CHECK(o.buttons==0);
        CHECK(r.up().buttons==0);
    }
    {
        Rig r; r.touch(900,500); CHECK(r.up().buttons==ButtonR3);
        CHECK(r.tick(60000).buttons==0);
        r.touch(900,500); CHECK(r.tick(230000).buttons==0); CHECK(r.up().buttons==0);
    }
    {
        Rig r; r.c.mode=Mode::VirtualStick; r.touch(900,500);
        CHECK(std::abs(r.touch(950,500).x-0.5f)<0.001f);
        CHECK(std::abs(r.touch(950,500).x-0.5f)<0.001f); CHECK(r.up().x==0);
    }
    {
        Rig r; r.touch(900,500); r.touch(909,500); r.f.time_us+=50000;
        CHECK(r.e.update(r.f,r.c).x==0); CHECK(!r.touch(930,500).touching);
        r.up(); CHECK(r.touch(930,500).touching);
    }
    {
        Rig r; r.touch(900,500); r.c.enabled=0; CHECK(r.touch(910,500).x==0);
        r.c.enabled=1; CHECK(r.touch(920,500).x==0); r.up(); CHECK(r.touch(920,500).x==0);
        CHECK(r.touch(922,500).x>0);
    }
    {
        int32_t x=16000,y=-2000; Output o; o.x=0.8f;
        Engine::mix(x,y,o,0.2f); CHECK(x==16000 && y==-2000);
        x=y=0; o.x=o.y=1; Engine::mix(x,y,o,0.2f);
        CHECK(std::hypot(static_cast<float>(x),static_cast<float>(y))<32768);
        x=32767;y=32767; o={}; Engine::mix(x,y,o,0.2f); CHECK(x==32767 && y==32767);
    }
    {
        Rig r; r.touch(900,500); r.f.count=17; CHECK(r.tick().x==0);
        Rig b; b.touch(900,500); b.f.sample=0; CHECK(!b.e.update(b.f,b.c).touching);
    }
    std::printf("PASS: %d core checks\n",checks);
}
