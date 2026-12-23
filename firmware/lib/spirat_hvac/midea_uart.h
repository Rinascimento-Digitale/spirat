#pragma once

#include "hvac_driver.h"

namespace spirat {

// Midea / Olimpia Splendid / Comfee / Bosch / Baxi UART dongle protocol (9600 bps, 8N1)
class MideaUart : public HvacDriver {
public:
    static constexpr uint8_t kSyncByte = 0xAA;
    static constexpr uint8_t kApplianceAC = 0xAC;
    static constexpr size_t kHeaderSize = 10;
    static constexpr size_t kMaxFrameSize = 64;
    static constexpr uint32_t kMaxMissedPolls = 6;

    explicit MideaUart(WriteFn write_fn = nullptr);

    const char* driverName() const override { return "midea_uart"; }
    SerialConfig serialConfig() const override { return {9600, 8, 'N', 1}; }
    const HvacState& state() const override { return state_; }
    bool applyCommand(const HvacCommand& cmd) override;
    bool feedByte(uint8_t byte) override;
    void poll(uint32_t step) override;

    static uint8_t computeCrc8(const uint8_t* body, size_t body_len);
    static uint8_t computeChecksum(const uint8_t* frame, size_t len_without_cs);
    static size_t buildQueryFrame(uint8_t* out, size_t max_len, uint8_t msg_id = 0x01);
    static size_t buildSetFrame(
        const HvacState& current,
        const HvacCommand& cmd,
        uint8_t* out,
        size_t max_len,
        HvacMode fallback_mode = HvacMode::Cool
    );

private:
    bool processFrame(const uint8_t* frame, size_t len);
    static uint8_t encodeMode(HvacMode mode);
    static HvacMode decodeMode(uint8_t raw);
    static uint8_t encodeFan(HvacFan fan);
    static HvacFan decodeFan(uint8_t raw);

    WriteFn write_fn_;
    HvacState state_{};
    HvacMode last_active_mode_ = HvacMode::Cool;
    uint32_t missed_polls_ = 0;
    uint8_t msg_id_ = 0;

    uint8_t rx_buf_[kMaxFrameSize]{};
    size_t rx_pos_ = 0;
    size_t rx_expected_ = 0;
};

}  // namespace spirat
