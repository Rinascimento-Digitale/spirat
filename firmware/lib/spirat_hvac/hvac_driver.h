#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

namespace spirat {

struct SerialConfig {
    uint32_t baud = 2400;
    uint8_t data_bits = 8;
    char parity = 'E';  // 'N', 'E', 'O'
    uint8_t stop_bits = 1;
};

enum class HvacMode : uint8_t {
    Off = 0,
    Heat,
    Dry,
    Cool,
    Fan,
    Auto
};

enum class HvacFan : uint8_t {
    Auto = 0,
    Quiet,
    Low,
    Medium,
    High,
    Turbo
};

enum class HvacVane : uint8_t {
    Auto = 0,
    Pos1,
    Pos2,
    Pos3,
    Pos4,
    Pos5,
    Swing
};

struct HvacState {
    bool connected = false;
    bool power = false;
    HvacMode mode = HvacMode::Off;
    float target_temp_c = 22.0f;
    float room_temp_c = 22.0f;
    HvacFan fan = HvacFan::Auto;
    HvacVane vane = HvacVane::Auto;
};

struct HvacCommand {
    bool has_power = false;
    bool power = false;

    bool has_mode = false;
    HvacMode mode = HvacMode::Cool;

    bool has_target_temp = false;
    float target_temp_c = 22.0f;

    bool has_fan = false;
    HvacFan fan = HvacFan::Auto;

    bool has_vane = false;
    HvacVane vane = HvacVane::Auto;
};

using WriteFn = std::function<void(const uint8_t*, size_t)>;

class HvacDriver {
public:
    virtual ~HvacDriver() = default;
    virtual const char* driverName() const = 0;
    virtual SerialConfig serialConfig() const = 0;
    virtual const HvacState& state() const = 0;
    virtual bool applyCommand(const HvacCommand& cmd) = 0;
    virtual bool feedByte(uint8_t byte) = 0;
    virtual void poll(uint32_t step) = 0;
};

// Multi-brand driver factory
std::unique_ptr<HvacDriver> createDriver(const char* name, WriteFn write_fn = nullptr);
const char* const* supportedDrivers(size_t& count);

// String helpers
const char* modeToString(HvacMode mode);
const char* fanToString(HvacFan fan);
const char* vaneToString(HvacVane vane);
bool parseMode(const char* str, HvacMode& out);
bool parseFan(const char* str, HvacFan& out);
bool parseVane(const char* str, HvacVane& out);

}  // namespace spirat
