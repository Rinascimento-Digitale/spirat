#pragma once

#include "hvac_driver.h"

namespace spirat {

// Daikin S21 serial protocol driver (2400 bps, 8E2)
class DaikinS21 : public HvacDriver {
public:
    static constexpr uint8_t kStx = 0x02;
    static constexpr uint8_t kEtx = 0x03;
    static constexpr uint8_t kAck = 0x06;
    static constexpr uint8_t kNak = 0x15;
    static constexpr size_t kMaxFrameSize = 32;

    explicit DaikinS21(WriteFn write_fn = nullptr);

    const char* driverName() const override { return "daikin_s21"; }
    SerialConfig serialConfig() const override { return {2400, 8, 'E', 2}; }
    const HvacState& state() const override { return state_; }
    bool applyCommand(const HvacCommand& cmd) override;
    bool feedByte(uint8_t byte) override;
    void poll(uint32_t step) override;

    static uint8_t computeChecksum(const uint8_t* payload, size_t len);
    static size_t buildFrame(const uint8_t* payload, size_t payload_len, uint8_t* out, size_t max_len);
    static size_t buildSetD1Frame(const HvacState& current, const HvacCommand& cmd, uint8_t* out, size_t max_len);

private:
    bool processFrame(const uint8_t* payload, size_t len);
    static uint8_t encodeMode(HvacMode mode);
    static HvacMode decodeMode(uint8_t raw);
    static uint8_t encodeFan(HvacFan fan);
    static HvacFan decodeFan(uint8_t raw);

    WriteFn write_fn_;
    HvacState state_{};

    uint8_t rx_buf_[kMaxFrameSize]{};
    size_t rx_pos_ = 0;
    bool in_frame_ = false;
};

}  // namespace spirat
