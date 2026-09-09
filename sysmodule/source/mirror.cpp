#include "mirror.hpp"
#include "ring.hpp"
#include <cstddef>
#include <cstring>

namespace tpnx {
static_assert(sizeof(HidSharedMemory)==0x40000);
static_assert(offsetof(HidSharedMemory,npad)==0x9a00);
static_assert(sizeof(HidNpadSharedMemoryEntry)==0x5000);
static_assert(sizeof(HidNpadCommonState)==0x28);
static_assert(offsetof(HidNpadInternalState,full_key_lifo)==0x28);

Mirror::~Mirror() { shmemClose(&modified); shmemClose(&real); }
Result Mirror::initialize(Handle h,uint64_t title) {
    title_id=title;
    shmemLoadRemote(&real,h,sizeof(HidSharedMemory),Perm_R);
    Result rc=shmemMap(&real);
    if(R_FAILED(rc)) return rc;
    rc=shmemCreate(&modified,sizeof(HidSharedMemory),Perm_Rw,Perm_R);
    if(R_FAILED(rc)) return rc;
    rc=shmemMap(&modified);
    if(R_FAILED(rc)) return rc;
    std::memset(shmemGetAddr(&modified),0,sizeof(HidSharedMemory));
    Config initial; update(initial,true);
    return 0;
}
void Mirror::reset() { engine_.reset(); output={}; last_touch_sample_=last_touch_time_=gesture_until_=0; }
uint64_t Mirror::buttons() const {
    const auto& n=static_cast<const HidSharedMemory*>(shmemGetAddr(const_cast<SharedMemory*>(&real)))->npad.entries[target_slot_].internal_state;
    const HidNpadCommonLifo* rings[]={&n.full_key_lifo,&n.handheld_lifo,&n.joy_dual_lifo};
    uint64_t buttons=0;
    for(const auto* r:rings) {
        const auto tail=acquire(r->header.tail);
        HidNpadCommonStateAtomicStorage c{};
        if(acquire(r->header.count) && tail<17 && read_cell(r->storage[tail],c) && (c.state.attributes&HidNpadAttribute_IsConnected))
            buttons|=c.state.buttons;
    }
    return buttons;
}
void Mirror::update(const Config& requested,bool paused) {
    auto& dst=*static_cast<HidSharedMemory*>(shmemGetAddr(&modified));
    const auto& src=*static_cast<const HidSharedMemory*>(shmemGetAddr(&real));
    Config config=requested;
    target_slot_=config.target_slot;
    if(paused) config.enabled=0;
    const uint64_t now=armTicksToNs(armGetSystemTick())/1000;
    bool good=true;
    // Metadata and unknown reserved regions are copied separately from every
    // active ring so readers never observe a partially copied ring header.
    std::memcpy(&dst.unique_pad,&src.unique_pad,sizeof(dst.unique_pad)); // Unused since HOS 5.
    std::memcpy(&dst.console_six_axis_sensor,&src.console_six_axis_sensor,sizeof(dst.console_six_axis_sensor));
    std::memcpy(dst.unk_x3C220,src.unk_x3C220,sizeof(dst.unk_x3C220));
    good &= mirror_ring(dst.debug_pad.lifo,src.debug_pad.lifo);
    good &= mirror_ring(dst.mouse.lifo,src.mouse.lifo);
    good &= mirror_ring(dst.keyboard.lifo,src.keyboard.lifo);
    good &= mirror_ring(dst.digitizer.lifo,src.digitizer.lifo);
    good &= mirror_ring(dst.home_button.lifo,src.home_button.lifo);
    good &= mirror_ring(dst.sleep_button.lifo,src.sleep_button.lifo);
    good &= mirror_ring(dst.capture_button.lifo,src.capture_button.lifo);
    for(size_t i=0;i<16;++i) good &= mirror_ring(dst.input_detector.entries[i].lifo,src.input_detector.entries[i].lifo);
    const bool ads=(buttons()&ButtonZL)!=0;
    const auto previous_time=last_touch_time_,previous_sample=last_touch_sample_;
    good &= mirror_ring(dst.touchscreen.lifo,src.touchscreen.lifo,[&](HidTouchScreenState& state,uint64_t newest) {
        Frame frame;
        frame.sample=state.sampling_number;
        if(previous_time && newest>previous_sample && now>=previous_time && now-previous_time<=100000) {
            frame.time_us=previous_time+(now-previous_time)*(state.sampling_number-previous_sample)/(newest-previous_sample);
        } else {
            const uint64_t age=(newest-state.sampling_number)*5000;
            frame.time_us=now>age ? now-age : 0;
        }
        frame.count=state.count>=0 && state.count<=16 ? static_cast<uint32_t>(state.count) : 17;
        frame.ads=ads;
        for(uint32_t i=0;i<std::min(frame.count,16u);++i)
            frame.touches[i]={state.touches[i].finger_id,static_cast<float>(state.touches[i].x),static_cast<float>(state.touches[i].y)};
        output=engine_.update(frame,config);
        last_touch_time_=frame.time_us; last_touch_sample_=frame.sample;
        if(output.consumed_count) gesture_until_=now+100000;
        int kept=0;
        for(int i=0;i<state.count && i<16;++i)
            if(!output.consumes(state.touches[i].finger_id)) state.touches[kept++]=state.touches[i];
        for(int i=kept;i<16;++i) state.touches[i]={};
        state.count=kept;
    });
    if(!config.enabled || (last_touch_time_ && now-last_touch_time_>40000)) {
        engine_.reset(); output={};
    }
    // A combined native gesture cannot be split into independent finger streams.
    good &= mirror_ring(dst.gesture.lifo,src.gesture.lifo,[&](HidGestureState& state,uint64_t) {
        if(config.enabled && config.consume_touch && now<gesture_until_) {
            const auto sequence=state.sampling_number; state={}; state.sampling_number=sequence;
        }
    });
    for(size_t i=0;i<10;++i) {
        auto& d=dst.npad.entries[i].internal_state;
        const auto& s=src.npad.entries[i].internal_state;
        std::memcpy(dst.npad.entries[i].pad,src.npad.entries[i].pad,sizeof(dst.npad.entries[i].pad));
        std::memcpy(&d,&s,offsetof(HidNpadInternalState,full_key_lifo));
        constexpr size_t start=offsetof(HidNpadInternalState,device_type);
        constexpr size_t end=offsetof(HidNpadInternalState,gc_trigger_lifo);
        std::memcpy(reinterpret_cast<char*>(&d)+start,reinterpret_cast<const char*>(&s)+start,end-start);
        constexpr size_t after=offsetof(HidNpadInternalState,lark_type_l_and_main);
        std::memcpy(reinterpret_cast<char*>(&d)+after,reinterpret_cast<const char*>(&s)+after,sizeof(d)-after);
        auto patch=[&](HidNpadCommonState& state,uint64_t) {
            if(i!=config.target_slot || !config.enabled || !(state.attributes&HidNpadAttribute_IsConnected)) return;
            Engine::mix(state.analog_stick_r.x,state.analog_stick_r.y,output,config.physical_priority);
            state.buttons|=output.buttons;
        };
        good &= mirror_ring(d.full_key_lifo,s.full_key_lifo,patch);
        good &= mirror_ring(d.handheld_lifo,s.handheld_lifo,patch);
        good &= mirror_ring(d.joy_dual_lifo,s.joy_dual_lifo,patch);
        good &= mirror_ring(d.joy_left_lifo,s.joy_left_lifo);
        good &= mirror_ring(d.joy_right_lifo,s.joy_right_lifo);
        good &= mirror_ring(d.palma_lifo,s.palma_lifo);
        good &= mirror_ring(d.system_ext_lifo,s.system_ext_lifo,patch);
        good &= mirror_ring(d.full_key_six_axis_sensor_lifo,s.full_key_six_axis_sensor_lifo);
        good &= mirror_ring(d.handheld_six_axis_sensor_lifo,s.handheld_six_axis_sensor_lifo);
        good &= mirror_ring(d.joy_dual_left_six_axis_sensor_lifo,s.joy_dual_left_six_axis_sensor_lifo);
        good &= mirror_ring(d.joy_dual_right_six_axis_sensor_lifo,s.joy_dual_right_six_axis_sensor_lifo);
        good &= mirror_ring(d.joy_left_six_axis_sensor_lifo,s.joy_left_six_axis_sensor_lifo);
        good &= mirror_ring(d.joy_right_six_axis_sensor_lifo,s.joy_right_six_axis_sensor_lifo);
        good &= mirror_ring(d.gc_trigger_lifo,s.gc_trigger_lifo);
    }
    ++updates;
    if(!good) error=1; // Read raced the producer; retain last complete samples and retry.
}
}
