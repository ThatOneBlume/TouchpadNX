#pragma once
#include <switch.h>
#include "core.hpp"

namespace tpnx {
class Mirror {
public:
    SharedMemory real{}, modified{};
    uint64_t title_id=0;
    uint64_t updates=0;
    uint32_t error=0;
    Output output{};
    Mirror()=default;
    Mirror(const Mirror&)=delete;
    ~Mirror();
    Result initialize(Handle real_handle,uint64_t title);
    void update(const Config& config,bool paused);
    void reset();
    uint64_t buttons() const;
private:
    Engine engine_;
    uint64_t last_touch_sample_=0,last_touch_time_=0,gesture_until_=0;
    uint32_t target_slot_=8;
};
}
