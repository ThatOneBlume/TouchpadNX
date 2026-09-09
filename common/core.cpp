#include "core.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace tpnx {
namespace {
bool range(float value, float low, float high) {
    return std::isfinite(value) && value >= low && value <= high;
}
bool has(const std::array<uint32_t,16>& ids, uint32_t count, uint32_t id) {
    for (uint32_t i=0; i<count; ++i) if (ids[i]==id) return true;
    return false;
}
void circle(float& x,float& y) {
    const float m = std::hypot(x,y);
    if (m>1) { x/=m; y/=m; }
}
}
bool valid(const Config& c) {
    return c.version==ProtocolVersion && c.enabled<=1 && c.consume_touch<=1 &&
        (c.mode==Mode::Trackpad || c.mode==Mode::VirtualStick) &&
        range(c.x,0,1200) && range(c.y,0,640) &&
        range(c.width,80,1280) && range(c.height,80,720) &&
        c.x+c.width<=1280 && c.y+c.height<=720 &&
        range(c.sensitivity_x,0.1f,5) && range(c.sensitivity_y,0.1f,5) &&
        range(c.full_scale_speed,100,5000) && range(c.acceleration,0,2) &&
        range(c.smoothing_ms,0,50) && range(c.motion_deadzone,0,8) &&
        range(c.ads_multiplier,0.1f,2) && range(c.stick_radius,20,300) &&
        range(c.physical_priority,0,1) && c.tap_r3<=1 && c.invert_y<=1 &&
        (c.target_slot==8 || c.target_slot==0) && c.visual_opacity<=100 &&
        static_cast<uint32_t>(c.visual_color)<static_cast<uint32_t>(VisualColor::Count);
}
bool decode_config(Config& out,const void* data,size_t size) {
    if(!data) return false;
    Config candidate;
    if(size==sizeof(Config)) {
        std::memcpy(&candidate,data,sizeof(candidate));
    } else if(size==LegacyConfigV2Size) {
        std::memcpy(&candidate,data,size);
        if(candidate.version!=2) return false;
        candidate.version=ProtocolVersion;
    } else {
        return false;
    }
    if(!valid(candidate)) return false;
    out=candidate;
    return true;
}
bool Output::consumes(uint32_t id) const { return has(consumed_ids,consumed_count,id); }
void Engine::reset() { *this = Engine{}; }

Output Engine::update(const Frame& f,const Config& c) {
    if (!valid(c) || !c.enabled || f.count>16) { reset(); return {}; }
    // A config change, focus loss, or enable must not turn an existing touch into input.
    if (wait_release_) {
        if (f.count==0) wait_release_=false;
        return {};
    }
    if (have_sample_ && (f.time_us<time_us_ || f.sample<sample_)) { reset(); return {}; }
    if (have_sample_ && f.sample==sample_) {
        // A stalled HID producer must never leave the camera rotating.
        if (f.time_us-time_us_>40000) { reset(); return {}; }
        if (f.time_us>=tap_until_us_) output_.buttons=0;
        return output_;
    }
    const uint64_t dt = have_sample_ ? f.time_us-time_us_ : 0;
    if (have_sample_ && dt>100000) { reset(); return {}; }
    have_sample_=true; sample_=f.sample; time_us_=f.time_us;
    output_={};

    std::array<uint32_t,16> current{};
    for (uint32_t i=0;i<f.count;++i) {
        if (!range(f.touches[i].x,0,1280) || !range(f.touches[i].y,0,720) || has(current,i,f.touches[i].id)) {
            reset(); return {};
        }
        current[i]=f.touches[i].id;
    }
    uint32_t retained=0;
    for(uint32_t i=0;i<captured_count_;++i)
        if(has(current,f.count,captured_ids_[i])) captured_ids_[retained++]=captured_ids_[i];
    captured_count_=retained;
    for(uint32_t i=0;i<f.count;++i) {
        const auto& t=f.touches[i];
        if(!has(previous_ids_,previous_count_,t.id) &&
           t.x>=c.x && t.x<c.x+c.width && t.y>=c.y && t.y<c.y+c.height) {
            captured_ids_[captured_count_++]=t.id;
            // A second finger never becomes the primary until all fingers lift.
            if(!have_primary_ && previous_count_==0 && captured_count_==1) {
                primary_=t.id; have_primary_=true; last_x_=anchor_x_=t.x; last_y_=anchor_y_=t.y;
                down_us_=f.time_us; distance_=0; tap_candidate_=true; smooth_x_=smooth_y_=0; last_motion_us_=0;
            }
        }
    }
    if(f.count>1) tap_candidate_=false;
    if(c.consume_touch) {
        output_.consumed_count=captured_count_;
        output_.consumed_ids=captured_ids_;
    }
    const Touch* primary=nullptr;
    for(uint32_t i=0;i<f.count;++i)
        if(have_primary_ && f.touches[i].id==primary_) primary=&f.touches[i];
    if(have_primary_ && !primary) {
        if(c.tap_r3 && tap_candidate_ && f.time_us-down_us_<=220000 && distance_<=8)
            tap_until_us_=f.time_us+50000;
        have_primary_=false; smooth_x_=smooth_y_=0; last_motion_us_=0;
    }
    if(primary) {
        output_.touching=true;
        const float dx=primary->x-last_x_, dy=primary->y-last_y_;
        distance_+=std::hypot(dx,dy);
        if(distance_>8) tap_candidate_=false;
        float x=0,y=0;
        if(c.mode==Mode::VirtualStick) {
            x=(primary->x-anchor_x_)/c.stick_radius;
            y=(primary->y-anchor_y_)/c.stick_radius;
            if(std::hypot(primary->x-anchor_x_,primary->y-anchor_y_)<=c.motion_deadzone) x=y=0;
        } else if(dt>0 && std::hypot(dx,dy)>c.motion_deadzone) {
            const float seconds=static_cast<float>(dt)*0.000001f;
            x=dx/seconds/c.full_scale_speed; y=dy/seconds/c.full_scale_speed;
            const float alpha=c.smoothing_ms==0 ? 1 : 1-std::exp(-static_cast<float>(dt)/(c.smoothing_ms*1000));
            x=smooth_x_+alpha*(x-smooth_x_); y=smooth_y_+alpha*(y-smooth_y_);
            smooth_x_=x; smooth_y_=y; last_motion_us_=f.time_us;
            // Apply acceleration to filtered velocity. Otherwise one-pixel
            // touchscreen quantization spikes are amplified before filtering.
            const float gain=1+c.acceleration*std::min(std::hypot(x,y),1.0f);
            x*=gain; y*=gain;
        } else if(c.mode==Mode::Trackpad && c.smoothing_ms>0 && last_motion_us_) {
            // Slow swipes contain repeated integer coordinates (+1, 0, +1, 0).
            // Bridge those zero-delta samples briefly instead of pulsing the
            // stick to center. A real lift still centers it immediately.
            const uint64_t hold_us=std::clamp<uint64_t>(static_cast<uint64_t>(c.smoothing_ms*1000)+8000,8000,40000);
            if(f.time_us-last_motion_us_<=hold_us) {
                x=smooth_x_; y=smooth_y_;
                const float gain=1+c.acceleration*std::min(std::hypot(x,y),1.0f);
                x*=gain; y*=gain;
            } else {
                smooth_x_=smooth_y_=0; last_motion_us_=0;
            }
        }
        if(c.mode==Mode::VirtualStick) smooth_x_=x, smooth_y_=y;
        const float ads=f.ads ? c.ads_multiplier : 1;
        output_.x=x*c.sensitivity_x*ads;
        output_.y=y*c.sensitivity_y*ads*(c.invert_y ? 1 : -1);
        circle(output_.x,output_.y);
        last_x_=primary->x; last_y_=primary->y;
    }
    if(f.time_us<tap_until_us_) output_.buttons=ButtonR3;
    previous_ids_=current; previous_count_=f.count;
    return output_;
}
void Engine::mix(int32_t& x,int32_t& y,const Output& o,float priority) {
    if(o.x==0 && o.y==0) return;
    const float px=static_cast<float>(x)/32767, py=static_cast<float>(y)/32767;
    if(std::hypot(px,py)>=priority && (x!=0 || y!=0)) return;
    float mx=px+o.x,my=py+o.y;
    circle(mx,my);
    x=static_cast<int32_t>(std::lround(mx*32767));
    y=static_cast<int32_t>(std::lround(my*32767));
}
}
