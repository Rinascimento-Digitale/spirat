#include "midea_uart.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace spirat {

MideaUart::MideaUart(WriteFn write_fn) : write_fn_(std::move(write_fn)) {}

uint8_t MideaUart::computeChecksum(const uint8_t* frame, size_t len_without_cs) {
    // Midea serial checksum: (~sum(bytes[1 .. len-1]) + 1) & 0xFF
    uint8_t sum = 0;
    for (size_t i = 1; i < len_without_cs; ++i) {
        sum = static_cast<uint8_t>(sum + frame[i]);
    }
    return static_cast<uint8_t>((~sum) + 1);
}

size_t MideaUart::buildQueryFrame(uint8_t* out, size_t max_len) {
    // 10-byte header + 21-byte 0x41 status query payload + 1-byte checksum = 32 bytes
    constexpr size_t kTotal = 32;
    if (max_len < kTotal) return 0;
    std::memset(out, 0, kTotal);
    out[0] = kSyncByte;
    out[1] = kTotal - 1;  // length excluding sync byte
    out[2] = kApplianceAC;
    out[9] = 0x03;        // message type: query
    out[10] = 0x41;       // query status body
    out[11] = 0x81;
    out[13] = 0xFF;
    out[14] = 0x03;
    out[kTotal - 1] = computeChecksum(out, kTotal - 1);
    return kTotal;
}

size_t MideaUart::buildSetFrame(
    const HvacState& current,
    const HvacCommand& cmd,
    uint8_t* out,
    size_t max_len
) {
    constexpr size_t kTotal = 36;
    if (max_len < kTotal) return 0;
    std::memset(out, 0, kTotal);

    bool target_power = current.power;
    HvacMode target_mode = current.mode;
    float target_temp = current.target_temp_c;
    HvacFan target_fan = current.fan;
    HvacVane target_vane = current.vane;

    if (cmd.has_mode) {
        if (cmd.mode == HvacMode::Off) {
            target_power = false;
        } else {
            target_power = true;
            target_mode = cmd.mode;
        }
    }
    if (cmd.has_power) target_power = cmd.power;
    if (cmd.has_target_temp) target_temp = std::clamp(cmd.target_temp_c, 17.0f, 30.0f);
    if (cmd.has_fan) target_fan = cmd.fan;
    if (cmd.has_vane) target_vane = cmd.vane;

    out[0] = kSyncByte;
    out[1] = kTotal - 1;
    out[2] = kApplianceAC;
    out[9] = 0x02;  // message type: set

    uint8_t* body = out + 10;
    body[0] = 0x40;                                  // set command
    body[1] = target_power ? 0x01 : 0x00;            // power bit
    int whole_temp = static_cast<int>(std::floor(std::clamp(target_temp, 17.0f, 30.0f)));
    bool half_deg = (target_temp - static_cast<float>(whole_temp)) >= 0.45f;
    uint8_t temp_nibble = static_cast<uint8_t>((whole_temp - 16) & 0x0F);
    body[2] = static_cast<uint8_t>((encodeMode(target_mode) << 5) | (half_deg ? 0x10 : 0x00) | temp_nibble);
    body[3] = encodeFan(target_fan);
    body[7] = (target_vane == HvacVane::Swing) ? 0x3C : 0x30;

    out[kTotal - 1] = computeChecksum(out, kTotal - 1);
    return kTotal;
}

bool MideaUart::applyCommand(const HvacCommand& cmd) {
    uint8_t frame[kMaxFrameSize];
    size_t len = buildSetFrame(state_, cmd, frame, sizeof(frame));
    if (len == 0) return false;
    if (write_fn_) write_fn_(frame, len);
    return true;
}

void MideaUart::poll(uint32_t) {
    uint8_t frame[kMaxFrameSize];
    size_t len = buildQueryFrame(frame, sizeof(frame));
    if (write_fn_ && len > 0) write_fn_(frame, len);
}

bool MideaUart::feedByte(uint8_t byte) {
    if (rx_pos_ == 0) {
        if (byte != kSyncByte) return false;
        rx_buf_[rx_pos_++] = byte;
        rx_expected_ = 0;
        return false;
    }

    rx_buf_[rx_pos_++] = byte;

    if (rx_pos_ == 2) {
        size_t total = static_cast<size_t>(byte) + 1;
        if (total < 12 || total > kMaxFrameSize) {
            rx_pos_ = 0;
            return false;
        }
        rx_expected_ = total;
        return false;
    }

    if (rx_expected_ > 0 && rx_pos_ == rx_expected_) {
        size_t total = rx_expected_;
        rx_pos_ = 0;
        rx_expected_ = 0;
        return processFrame(rx_buf_, total);
    }

    if (rx_pos_ >= kMaxFrameSize) {
        rx_pos_ = 0;
        rx_expected_ = 0;
    }
    return false;
}

bool MideaUart::processFrame(const uint8_t* frame, size_t len) {
    if (len < 22) return false;
    if (frame[len - 1] != computeChecksum(frame, len - 1)) return false;
    if (frame[2] != kApplianceAC) return false;

    const uint8_t* body = frame + 10;
    if (body[0] != 0xC0) return false;  // 0xC0 = standard status response

    state_.connected = true;
    state_.power = (body[1] & 0x01) != 0;
    uint8_t raw_mode = static_cast<uint8_t>((body[2] >> 5) & 0x07);
    state_.mode = state_.power ? decodeMode(raw_mode) : HvacMode::Off;

    float t = static_cast<float>((body[2] & 0x0F) + 16);
    if (body[2] & 0x10) t += 0.5f;
    state_.target_temp_c = t;
    state_.fan = decodeFan(body[3] & 0x7F);
    state_.vane = ((body[7] & 0x0F) == 0x0C) ? HvacVane::Swing : HvacVane::Auto;

    // Indoor temperature byte: (body[11] - 50) / 2.0C
    if (len > 22 && body[11] >= 50) {
        state_.room_temp_c = static_cast<float>(body[11] - 50) / 2.0f;
    }
    return true;
}

uint8_t MideaUart::encodeMode(HvacMode mode) {
    switch (mode) {
        case HvacMode::Auto: return 1;
        case HvacMode::Cool: return 2;
        case HvacMode::Dry: return 3;
        case HvacMode::Heat: return 4;
        case HvacMode::Fan: return 5;
        case HvacMode::Off: return 2;
    }
    return 1;
}

HvacMode MideaUart::decodeMode(uint8_t raw) {
    switch (raw) {
        case 1: return HvacMode::Auto;
        case 2: return HvacMode::Cool;
        case 3: return HvacMode::Dry;
        case 4: return HvacMode::Heat;
        case 5: return HvacMode::Fan;
        default: return HvacMode::Auto;
    }
}

uint8_t MideaUart::encodeFan(HvacFan fan) {
    switch (fan) {
        case HvacFan::Quiet: return 20;
        case HvacFan::Low: return 40;
        case HvacFan::Medium: return 60;
        case HvacFan::High: return 80;
        case HvacFan::Turbo: return 100;
        case HvacFan::Auto: return 102;
    }
    return 102;
}

HvacFan MideaUart::decodeFan(uint8_t raw) {
    if (raw >= 101) return HvacFan::Auto;
    if (raw >= 90) return HvacFan::Turbo;
    if (raw >= 70) return HvacFan::High;
    if (raw >= 50) return HvacFan::Medium;
    if (raw >= 30) return HvacFan::Low;
    return HvacFan::Quiet;
}

}  // namespace spirat
