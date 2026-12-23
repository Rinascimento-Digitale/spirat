#pragma once

#include "hvac_driver.h"

namespace spirat {

// Daikin S21 serial protocol driver (2400 bps, 8E2, half-duplex ACK/NAK stop-and-wait)
class DaikinS21 : public HvacDriver {
public:
    static constexpr uint8_t kStx = 0x02;
    static constexpr uint8_t kEtx = 0x03;
    static constexpr uint8_t kAck = 0x06;
    static constexpr uint8_t kNak = 0x15;
    static constexpr size_t kMaxFrameSize = 32;
    static constexpr uint32_t kMaxMissedPolls = 6;

    explicit DaikinS21(WriteFn write_fn = nullptr);

    const char* driverName() const override { return "daikin_s21"; }
    SerialConfig serialConfig() const override { return {2400, 8, 'E', 2}; }
    const HvacState& state() const override { return state_; }
    bool applyCommand(const HvacCommand& cmd) override;
    bool feedByte(uint8_t byte) override;
    void poll(uint32_t step) override;

    static uint8_t computeChecksum(const uint8_t* payload, size_t len);
    static size_t buildFrame(const uint8_t* payload, size_t payload_len, uint8_t* out, size_t max_len);
    static size_t buildSetD1Frame(
        const HvacState& current,
        const HvacCommand& cmd,
        uint8_t* out,
        size_t max_len,
        HvacMode fallback_mode = HvacMode::Cool
    );
    static size_t buildSetD5Frame(HvacVane vane, uint8_t* out, size_t max_len);

private:
    enum class BusPhase : uint8_t {
        Idle = 0,
        WaitQueryAck,
        WaitQueryFrame,
        WaitSetAck
    };

    void flushPendingOrSend(const uint8_t* frame, size_t len, BusPhase next_phase);
    bool processFrame(const uint8_t* payload, size_t len);
    static uint8_t encodeMode(HvacMode mode);
    static HvacMode decodeMode(uint8_t raw);
    static uint8_t encodeFan(HvacFan fan);
    static HvacFan decodeFan(uint8_t raw);

    WriteFn write_fn_;
    HvacState state_{};
    HvacMode last_active_mode_ = HvacMode::Cool;
    BusPhase phase_ = BusPhase::Idle;
    uint32_t missed_polls_ = 0;

    bool pending_d1_ = false;
    uint8_t d1_frame_[16]{};
    size_t d1_len_ = 0;

    bool pending_d5_ = false;
    uint8_t d5_frame_[16]{};
    size_t d5_len_ = 0;

    uint8_t rx_buf_[kMaxFrameSize]{};
    size_t rx_pos_ = 0;
    bool in_frame_ = false;
};

}  // namespace spirat
