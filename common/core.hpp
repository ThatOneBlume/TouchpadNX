#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace tpnx {
constexpr uint32_t ProtocolVersion = 3;
constexpr uint64_t ProgramId = 0x00FF54504E580001ULL;
constexpr uint64_t ButtonR3 = 1ULL << 5;
constexpr uint64_t ButtonZL = 1ULL << 8;
constexpr uint64_t ToggleChord = (1ULL << 6) | (1ULL << 7) | (1ULL << 11); // L + R + Minus
enum class Mode : uint32_t { Trackpad, VirtualStick };
enum class VisualColor : uint32_t { Cyan, Green, Blue, Red, Orange, Purple, White, Black, Count };

// All coordinates are in the Switch touchscreen's 1280 x 720 space.
struct Config {
    uint32_t version = ProtocolVersion;
    uint32_t enabled = 0;
    Mode mode = Mode::Trackpad;
    uint32_t consume_touch = 1;
    float x = 774, y = 400, width = 486, height = 300;
    float sensitivity_x = 1.35f, sensitivity_y = 1.15f;
    float full_scale_speed = 900; // Pixels/second, independent of poll frequency.
    float acceleration = 0.20f;
    float smoothing_ms = 24;
    float motion_deadzone = 0.5f; // Pixels per touchscreen sample, radial.
    float ads_multiplier = 0.5f;
    float stick_radius = 100;
    float physical_priority = 0.20f;
    uint32_t tap_r3 = 1;
    uint32_t invert_y = 0;
    uint32_t target_slot = 8; // Handheld. 0 means player 1; never all players.
    uint32_t visual_opacity = 25; // Percent. Zero makes the HUD invisible.
    VisualColor visual_color = VisualColor::Cyan;
};
constexpr size_t LegacyConfigV2Size = offsetof(Config, visual_opacity);
static_assert(LegacyConfigV2Size==80);
static_assert(sizeof(Config)==88);
bool valid(const Config& c);
bool decode_config(Config& out, const void* data, size_t size);

struct Touch { uint32_t id; float x, y; };
struct Frame {
    uint64_t sample = 0;
    uint64_t time_us = 0;
    uint32_t count = 0;
    std::array<Touch,16> touches{};
    bool ads = false;
};
struct Output {
    float x = 0, y = 0;
    uint64_t buttons = 0;
    uint32_t consumed_count = 0;
    std::array<uint32_t,16> consumed_ids{};
    bool touching = false;
    bool consumes(uint32_t id) const;
};

class Engine {
public:
    Output update(const Frame& frame, const Config& config);
    void reset();
    static void mix(int32_t& x, int32_t& y, const Output& touch, float physical_priority);
private:
    Output output_{};
    std::array<uint32_t,16> previous_ids_{}, captured_ids_{};
    uint32_t previous_count_ = 0, captured_count_ = 0, primary_ = 0;
    uint64_t sample_ = 0, time_us_ = 0, down_us_ = 0, tap_until_us_ = 0, last_motion_us_ = 0;
    float last_x_ = 0, last_y_ = 0, anchor_x_ = 0, anchor_y_ = 0;
    float smooth_x_ = 0, smooth_y_ = 0, distance_ = 0;
    bool have_sample_ = false, have_primary_ = false, tap_candidate_ = false;
    bool wait_release_ = true;
};

struct Status {
    uint32_t version = ProtocolVersion;
    uint32_t session_count = 0;
    uint64_t title_id = 0;
    uint64_t updates = 0;
    uint32_t last_error = 0;
    uint32_t touching = 0;
    int32_t stick_x = 0, stick_y = 0;
    uint32_t paused = 0;
    uint32_t reserved = 0;
};
}
