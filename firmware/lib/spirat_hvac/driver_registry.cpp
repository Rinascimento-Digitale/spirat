#include "hvac_driver.h"
#include "mitsubishi_cn105.h"
#include "daikin_s21.h"
#include "midea_uart.h"

#include <algorithm>
#include <cstring>

namespace spirat {

namespace {

class DemoDriver : public HvacDriver {
public:
    DemoDriver() {
        state_.connected = true;
        state_.power = true;
        state_.mode = HvacMode::Cool;
        state_.target_temp_c = 22.0f;
        state_.room_temp_c = 23.5f;
        state_.fan = HvacFan::Auto;
        state_.vane = HvacVane::Auto;
    }

    const char* driverName() const override { return "demo"; }
    SerialConfig serialConfig() const override { return {9600, 8, 'N', 1}; }
    const HvacState& state() const override { return state_; }

    bool applyCommand(const HvacCommand& cmd) override {
        if (!cmd.has_power && !cmd.has_mode && !cmd.has_target_temp && !cmd.has_fan && !cmd.has_vane) {
            return false;
        }
        if (cmd.has_mode) {
            if (cmd.mode == HvacMode::Off) {
                state_.power = false;
                state_.mode = HvacMode::Off;
            } else {
                state_.power = true;
                state_.mode = cmd.mode;
                last_active_mode_ = cmd.mode;
            }
        }
        if (cmd.has_power) {
            state_.power = cmd.power;
            state_.mode = cmd.power ? last_active_mode_ : HvacMode::Off;
        }
        if (cmd.has_target_temp) {
            state_.target_temp_c = std::clamp(cmd.target_temp_c, 10.0f, 31.0f);
        }
        if (cmd.has_fan) state_.fan = cmd.fan;
        if (cmd.has_vane) state_.vane = cmd.vane;
        return true;
    }

    bool feedByte(uint8_t) override { return false; }
    void poll(uint32_t) override {}

private:
    HvacState state_{};
    HvacMode last_active_mode_ = HvacMode::Cool;
};

constexpr const char* kDrivers[] = {
    "mitsubishi_cn105",
    "daikin_s21",
    "midea_uart",
    "demo",
};

}  // namespace

std::unique_ptr<HvacDriver> createDriver(const char* name, WriteFn write_fn) {
    if (!name || std::strcmp(name, "mitsubishi_cn105") == 0) {
        return std::make_unique<MitsubishiCN105>(std::move(write_fn));
    }
    if (std::strcmp(name, "daikin_s21") == 0) {
        return std::make_unique<DaikinS21>(std::move(write_fn));
    }
    if (std::strcmp(name, "midea_uart") == 0) {
        return std::make_unique<MideaUart>(std::move(write_fn));
    }
    if (std::strcmp(name, "demo") == 0) {
        return std::make_unique<DemoDriver>();
    }
    return nullptr;
}

const char* const* supportedDrivers(size_t& count) {
    count = sizeof(kDrivers) / sizeof(kDrivers[0]);
    return kDrivers;
}

const char* modeToString(HvacMode mode) {
    switch (mode) {
        case HvacMode::Off: return "off";
        case HvacMode::Heat: return "heat";
        case HvacMode::Dry: return "dry";
        case HvacMode::Cool: return "cool";
        case HvacMode::Fan: return "fan_only";
        case HvacMode::Auto: return "auto";
    }
    return "off";
}

const char* fanToString(HvacFan fan) {
    switch (fan) {
        case HvacFan::Auto: return "auto";
        case HvacFan::Quiet: return "quiet";
        case HvacFan::Low: return "low";
        case HvacFan::Medium: return "medium";
        case HvacFan::High: return "high";
        case HvacFan::Turbo: return "turbo";
    }
    return "auto";
}

const char* vaneToString(HvacVane vane) {
    switch (vane) {
        case HvacVane::Auto: return "auto";
        case HvacVane::Pos1: return "1";
        case HvacVane::Pos2: return "2";
        case HvacVane::Pos3: return "3";
        case HvacVane::Pos4: return "4";
        case HvacVane::Pos5: return "5";
        case HvacVane::Swing: return "swing";
    }
    return "auto";
}

bool parseMode(const char* str, HvacMode& out) {
    if (!str) return false;
    if (std::strcmp(str, "off") == 0) { out = HvacMode::Off; return true; }
    if (std::strcmp(str, "heat") == 0) { out = HvacMode::Heat; return true; }
    if (std::strcmp(str, "dry") == 0) { out = HvacMode::Dry; return true; }
    if (std::strcmp(str, "cool") == 0) { out = HvacMode::Cool; return true; }
    if (std::strcmp(str, "fan_only") == 0 || std::strcmp(str, "fan") == 0) { out = HvacMode::Fan; return true; }
    if (std::strcmp(str, "auto") == 0 || std::strcmp(str, "heat_cool") == 0) { out = HvacMode::Auto; return true; }
    return false;
}

bool parseFan(const char* str, HvacFan& out) {
    if (!str) return false;
    if (std::strcmp(str, "auto") == 0) { out = HvacFan::Auto; return true; }
    if (std::strcmp(str, "quiet") == 0) { out = HvacFan::Quiet; return true; }
    if (std::strcmp(str, "low") == 0) { out = HvacFan::Low; return true; }
    if (std::strcmp(str, "medium") == 0) { out = HvacFan::Medium; return true; }
    if (std::strcmp(str, "high") == 0) { out = HvacFan::High; return true; }
    if (std::strcmp(str, "turbo") == 0) { out = HvacFan::Turbo; return true; }
    return false;
}

bool parseVane(const char* str, HvacVane& out) {
    if (!str) return false;
    if (std::strcmp(str, "auto") == 0) { out = HvacVane::Auto; return true; }
    if (std::strcmp(str, "1") == 0) { out = HvacVane::Pos1; return true; }
    if (std::strcmp(str, "2") == 0) { out = HvacVane::Pos2; return true; }
    if (std::strcmp(str, "3") == 0) { out = HvacVane::Pos3; return true; }
    if (std::strcmp(str, "4") == 0) { out = HvacVane::Pos4; return true; }
    if (std::strcmp(str, "5") == 0) { out = HvacVane::Pos5; return true; }
    if (std::strcmp(str, "swing") == 0) { out = HvacVane::Swing; return true; }
    return false;
}

}  // namespace spirat
