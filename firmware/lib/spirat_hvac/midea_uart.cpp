#include "midea_uart.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace spirat {

MideaUart::MideaUart(WriteFn write_fn) : write_fn_(std::move(write_fn)) {}

uint8_t MideaUart::computeCrc8(const uint8_t* body, size_t body_len) {
    // Reflected CRC-8/MAXIM (poly 0x8C, init 0x00) used across Midea FrameData payloads
    uint8_t crc = 0x00;
    for (size_t i = 0; i < body_len; ++i) {
        crc ^= body[i];
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 0x01) {
                crc = static_cast<uint8_t>((crc >> 1) ^ 0x8C);
            } else {
                crc >>= 1;
            }
        }
    }
    return crc;
}

uint8_t MideaUart::computeChecksum(const uint8_t* frame, size_t len_without_cs) {
    uint8_t cs = 0;
    for (size_t i = 1; i < len_without_cs; ++i) {
        cs = static_cast<uint8_t>(cs - frame[i]);
    }
    return cs;
}

size_t MideaUart::buildQueryFrame(uint8_t* out, size_t max_len, uint8_t msg_id) {
    // 10-byte header + 22-byte 0x41 QueryStateData + 1-byte CRC8 + 1-byte CS = 34 bytes
    constexpr size_t kBodyLen = 22;
    constexpr size_t kTotal = kHeaderSize + kBodyLen + 2;
    if (max_len < kTotal) return 0;
    std::memset(out, 0, kTotal);

    out[0] = kSyncByte;
    out[1] = kTotal - 1;
    out[2] = kApplianceAC;
    out[3] = static_cast<uint8_t>(out[1] ^ out[2]);
    out[9] = 0x03;  // FRAME_TYPE_QUERY

    uint8_t* body = out + kHeaderSize;
    body[0] = 0x41;
    body[1] = 0x81;
    body[3] = 0xFF;
    body[4] = 0x03;
    body[5] = 0xFF;
    body[7] = 0x02;
    body[20] = 0x03;
    body[21] = msg_id;
    body[kBodyLen] = computeCrc8(body, kBodyLen);

    out[kTotal - 1] = computeChecksum(out, kTotal - 1);
    return kTotal;
}

size_t MideaUart::buildSetFrame(
    const HvacState& current,
    const HvacCommand& cmd,
    uint8_t* out,
    size_t max_len,
    HvacMode fallback_mode
) {
    // 10-byte header + 24-byte 0x40 StatusData + 1-byte CRC8 + 1-byte CS = 36 bytes
    constexpr size_t kBodyLen = 24;
    constexpr size_t kTotal = kHeaderSize + kBodyLen + 2;
    if (max_len < kTotal) return 0;
    std::memset(out, 0, kTotal);

    bool target_power = current.power;
    HvacMode active_mode = (current.mode != HvacMode::Off) ? current.mode : fallback_mode;
    float target_temp = current.target_temp_c;
    HvacFan target_fan = current.fan;
    HvacVane target_vane = current.vane;

    if (cmd.has_mode) {
        if (cmd.mode == HvacMode::Off) {
            target_power = false;
        } else {
            target_power = true;
            active_mode = cmd.mode;
        }
    }
    if (cmd.has_power) target_power = cmd.power;
    if (cmd.has_target_temp) target_temp = std::clamp(cmd.target_temp_c, 16.0f, 30.0f);
    target_temp = std::clamp(target_temp, 16.0f, 30.0f);
    if (cmd.has_fan) target_fan = cmd.fan;
    if (cmd.has_vane) target_vane = cmd.vane;

    out[0] = kSyncByte;
    out[1] = kTotal - 1;
    out[2] = kApplianceAC;
    out[3] = static_cast<uint8_t>(out[1] ^ out[2]);
    out[9] = 0x02;  // FRAME_TYPE_CONTROL

    uint8_t* body = out + kHeaderSize;
    body[0] = 0x40;
    // Bit 1 (0x02) = command confirm mask (mandatory on Midea units); Bit 0 (0x01) = power
    body[1] = static_cast<uint8_t>(0x02 | (target_power ? 0x01 : 0x00));

    uint8_t quarter_steps = static_cast<uint8_t>(target_temp * 4.0f) + 1;
    uint8_t integer_c = quarter_steps / 4;
    body[18] = static_cast<uint8_t>((integer_c - 12) & 0x1F);  // extended 16..30C field
    uint8_t clamped_nibble = (integer_c >= 17 && integer_c <= 30) ? static_cast<uint8_t>(integer_c - 16) : 1;
    uint8_t half_bit = static_cast<uint8_t>((quarter_steps & 0x02) << 3);
    body[2] = static_cast<uint8_t>((encodeMode(active_mode) << 5) | half_bit | clamped_nibble);

    body[3] = encodeFan(target_fan);
    body[4] = 0x7F;  // on-timer inactive
    body[5] = 0x7F;  // off-timer inactive
    body[7] = (target_vane == HvacVane::Swing) ? 0x3C : 0x30;
    body[kBodyLen] = computeCrc8(body, kBodyLen);

    out[kTotal - 1] = computeChecksum(out, kTotal - 1);
    return kTotal;
}

bool MideaUart::applyCommand(const HvacCommand& cmd) {
    uint8_t frame[kMaxFrameSize];
    size_t len = buildSetFrame(state_, cmd, frame, sizeof(frame), last_active_mode_);
    if (len == 0) return false;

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
    if (cmd.has_target_temp) state_.target_temp_c = std::clamp(cmd.target_temp_c, 16.0f, 30.0f);
    if (cmd.has_fan) state_.fan = cmd.fan;
    if (cmd.has_vane) state_.vane = cmd.vane;

    if (write_fn_) write_fn_(frame, len);
    return true;
}

void MideaUart::poll(uint32_t) {
    if (state_.connected && ++missed_polls_ > kMaxMissedPolls) {
        state_.connected = false;
    }
    uint8_t frame[kMaxFrameSize];
    size_t len = buildQueryFrame(frame, sizeof(frame), ++msg_id_);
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
        if (total < 14 || total > kMaxFrameSize) {
            rx_pos_ = (byte == kSyncByte) ? 1 : 0;
            if (rx_pos_ == 1) rx_buf_[0] = kSyncByte;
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
    if (len < kHeaderSize + 14) return false;  // need at least body[0..11] + CRC8 + CS
    if (frame[len - 1] != computeChecksum(frame, len - 1)) return false;
    if (frame[2] != kApplianceAC) return false;

    const uint8_t* body = frame + kHeaderSize;
    size_t body_with_crc_len = len - kHeaderSize - 1;
    size_t payload_len = body_with_crc_len - 1;
    if (body[payload_len] != computeCrc8(body, payload_len)) return false;
    if (body[0] != 0xC0) return false;

    missed_polls_ = 0;
    state_.connected = true;
    state_.power = (body[1] & 0x01) != 0;
    HvacMode decoded = decodeMode(static_cast<uint8_t>((body[2] >> 5) & 0x07));
    last_active_mode_ = decoded;
    state_.mode = state_.power ? decoded : HvacMode::Off;

    uint8_t base_c = static_cast<uint8_t>((body[2] & 0x0F) + 16);
    if (payload_len > 13) {
        uint8_t ext_c = static_cast<uint8_t>(body[13] & 0x1F);
        if (ext_c != 0) base_c = static_cast<uint8_t>(ext_c + 12);
    }
    float t = static_cast<float>(base_c);
    if (body[2] & 0x10) t += 0.5f;
    state_.target_temp_c = t;

    state_.fan = decodeFan(body[3] & 0x7F);
    state_.vane = ((body[7] & 0x0F) == 0x0C) ? HvacVane::Swing : HvacVane::Auto;

    if (payload_len > 11 && body[11] != 0x00 && body[11] != 0xFF) {
        int raw_int = static_cast<int>(body[11]) - 50;
        int tenths = (payload_len > 15) ? static_cast<int>(body[15] & 0x0F) : 0;
        if (tenths > 0 && tenths < 10) {
            state_.room_temp_c = static_cast<float>(raw_int / 2) +
                                 static_cast<float>(tenths) * ((raw_int >= 0) ? 0.1f : -0.1f);
        } else {
            state_.room_temp_c = static_cast<float>(raw_int) * 0.5f;
        }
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
