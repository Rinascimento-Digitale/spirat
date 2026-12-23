#pragma once

#include "hvac_driver.h"
#include <cstddef>
#include <cstdint>
#include <functional>

namespace spirat {

class MitsubishiCN105 : public HvacDriver {
public:
    static constexpr uint8_t kStartByte = 0xFC;
    static constexpr size_t kHeaderSize = 5;
    static constexpr size_t kMaxPayloadSize = 16;
    static constexpr size_t kMaxPacketSize = kHeaderSize + kMaxPayloadSize + 1;

    static constexpr uint8_t kTypeConnectReq = 0x5A;
    static constexpr uint8_t kTypeConnectAck = 0x7A;
    static constexpr uint8_t kTypeInfoReq = 0x42;
    static constexpr uint8_t kTypeInfoRes = 0x62;
    static constexpr uint8_t kTypeSetReq = 0x41;
    static constexpr uint8_t kTypeSetAck = 0x61;

    using WriteFn = std::function<void(const uint8_t*, size_t)>;

    explicit MitsubishiCN105(WriteFn write_fn = nullptr);

    const char* driverName() const override { return "mitsubishi_cn105"; }
    const HvacState& state() const override { return state_; }
    bool applyCommand(const HvacCommand& cmd) override;

    // Protocol helpers (public for unit testing)
    static uint8_t computeChecksum(const uint8_t* data, size_t len);
    static size_t buildConnectPacket(uint8_t* out, size_t max_len);
    static size_t buildInfoRequestPacket(uint8_t info_code, uint8_t* out, size_t max_len);
    static size_t buildSetPacket(const HvacState& current, const HvacCommand& cmd, uint8_t* out, size_t max_len);

    // Feed incoming UART bytes one by one; returns true when a valid packet was processed.
    bool feedByte(uint8_t byte);

    // Send handshake / polling packets through write_fn_
    void sendConnect();
    void requestSettings();
    void requestRoomTemp();

private:
    bool processPacket(const uint8_t* pkt, size_t len);
    static uint8_t encodeMode(HvacMode mode);
    static HvacMode decodeMode(uint8_t raw);
    static uint8_t encodeFan(HvacFan fan);
    static HvacFan decodeFan(uint8_t raw);
    static uint8_t encodeVane(HvacVane vane);
    static HvacVane decodeVane(uint8_t raw);

    WriteFn write_fn_;
    HvacState state_{};

    uint8_t rx_buf_[kMaxPacketSize]{};
    size_t rx_pos_ = 0;
    size_t rx_expected_ = 0;
};

}  // namespace spirat
