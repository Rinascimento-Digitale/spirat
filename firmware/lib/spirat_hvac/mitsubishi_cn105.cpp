#include "mitsubishi_cn105.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace spirat {

MitsubishiCN105::MitsubishiCN105(WriteFn write_fn) : write_fn_(std::move(write_fn)) {}

uint8_t MitsubishiCN105::computeChecksum(const uint8_t* data, size_t len) {
    uint8_t sum = 0;
    for (size_t i = 0; i < len; ++i) {
        sum = static_cast<uint8_t>(sum + data[i]);
    }
    return static_cast<uint8_t>(0xFC - sum);
}

size_t MitsubishiCN105::buildConnectPacket(uint8_t* out, size_t max_len) {
    constexpr size_t kLen = 8;
    if (max_len < kLen) return 0;
    out[0] = kStartByte;
    out[1] = kTypeConnectReq;
    out[2] = 0x01;
    out[3] = 0x30;
    out[4] = 0x02;
    out[5] = 0xCA;
    out[6] = 0x01;
    out[7] = computeChecksum(out, 7);
    return kLen;
}

size_t MitsubishiCN105::buildInfoRequestPacket(uint8_t info_code, uint8_t* out, size_t max_len) {
    constexpr size_t kLen = kHeaderSize + kMaxPayloadSize + 1;
    if (max_len < kLen) return 0;
    std::memset(out, 0, kLen);
    out[0] = kStartByte;
    out[1] = kTypeInfoReq;
    out[2] = 0x01;
    out[3] = 0x30;
    out[4] = kMaxPayloadSize;
    out[5] = info_code;
    out[kLen - 1] = computeChecksum(out, kLen - 1);
    return kLen;
}

size_t MitsubishiCN105::buildSetPacket(
    const HvacState& current,
    const HvacCommand& cmd,
    uint8_t* out,
    size_t max_len,
    HvacMode fallback_mode,
    bool half_degree_mode
) {
    constexpr size_t kLen = kHeaderSize + kMaxPayloadSize + 1;
    if (max_len < kLen) return 0;
    std::memset(out, 0, kLen);

    out[0] = kStartByte;
    out[1] = kTypeSetReq;
    out[2] = 0x01;
    out[3] = 0x30;
    out[4] = kMaxPayloadSize;

    uint8_t* p = out + kHeaderSize;
    p[0] = 0x01;

    uint8_t mask = 0x00;
    bool target_power = current.power;
    HvacMode active_mode = (current.mode != HvacMode::Off) ? current.mode : fallback_mode;
    float target_temp = current.target_temp_c;
    HvacFan target_fan = current.fan;
    HvacVane target_vane = current.vane;

    if (cmd.has_mode) {
        if (cmd.mode == HvacMode::Off) {
            mask |= 0x01;
            target_power = false;
        } else {
            mask |= 0x01 | 0x02;
            target_power = true;
            active_mode = cmd.mode;
        }
    }
    if (cmd.has_power) {
        mask |= 0x01;
        target_power = cmd.power;
    }
    float min_t = (active_mode == HvacMode::Heat) ? 10.0f : 16.0f;
    if (cmd.has_target_temp) {
        mask |= 0x04;
        target_temp = std::clamp(cmd.target_temp_c, min_t, 31.0f);
    }
    if (cmd.has_fan) {
        mask |= 0x08;
        target_fan = cmd.fan;
    }
    if (cmd.has_vane) {
        mask |= 0x10;
        target_vane = cmd.vane;
    }

    p[1] = mask;
    p[3] = target_power ? 0x01 : 0x00;
    p[4] = encodeMode(active_mode);
    if (half_degree_mode) {
        p[14] = static_cast<uint8_t>(0x80 + static_cast<int>(std::lround(std::clamp(target_temp, min_t, 31.0f) * 2.0f)));
    } else {
        int rounded_temp = static_cast<int>(std::lround(std::clamp(target_temp, 16.0f, 31.0f)));
        p[5] = static_cast<uint8_t>(31 - rounded_temp);
    }
    p[6] = encodeFan(target_fan);
    p[7] = encodeVane(target_vane);

    out[kLen - 1] = computeChecksum(out, kLen - 1);
    return kLen;
}

bool MitsubishiCN105::applyCommand(const HvacCommand& cmd) {
    uint8_t pkt[kMaxPacketSize];
    bool use_half_deg = half_degree_mode_ || (cmd.has_target_temp && std::fabs(cmd.target_temp_c - std::round(cmd.target_temp_c)) > 0.1f);
    size_t len = buildSetPacket(state_, cmd, pkt, sizeof(pkt), last_active_mode_, use_half_deg);
    if (len == 0) return false;

    // Optimistic state update so back-to-back single-field commands and immediate UI refreshes stay consistent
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
        float min_t = (last_active_mode_ == HvacMode::Heat) ? 10.0f : 16.0f;
        state_.target_temp_c = std::clamp(cmd.target_temp_c, min_t, 31.0f);
    }
    if (cmd.has_fan) state_.fan = cmd.fan;
    if (cmd.has_vane) state_.vane = cmd.vane;

    if (write_fn_) write_fn_(pkt, len);
    return true;
}

void MitsubishiCN105::sendConnect() {
    uint8_t pkt[kMaxPacketSize];
    size_t len = buildConnectPacket(pkt, sizeof(pkt));
    if (write_fn_ && len > 0) write_fn_(pkt, len);
}

void MitsubishiCN105::requestSettings() {
    uint8_t pkt[kMaxPacketSize];
    size_t len = buildInfoRequestPacket(0x02, pkt, sizeof(pkt));
    if (write_fn_ && len > 0) write_fn_(pkt, len);
}

void MitsubishiCN105::requestRoomTemp() {
    uint8_t pkt[kMaxPacketSize];
    size_t len = buildInfoRequestPacket(0x03, pkt, sizeof(pkt));
    if (write_fn_ && len > 0) write_fn_(pkt, len);
}

void MitsubishiCN105::poll(uint32_t step) {
    if (state_.connected && ++missed_polls_ > kMaxMissedPolls) {
        state_.connected = false;
    }
    if (!state_.connected) {
        sendConnect();
        return;
    }
    if ((step % 2) == 0) {
        requestSettings();
    } else {
        requestRoomTemp();
    }
}

bool MitsubishiCN105::feedByte(uint8_t byte) {
    if (rx_pos_ == 0) {
        if (byte != kStartByte) return false;
        rx_buf_[rx_pos_++] = byte;
        rx_expected_ = 0;
        return false;
    }

    rx_buf_[rx_pos_++] = byte;

    if (rx_pos_ == kHeaderSize) {
        if (rx_buf_[2] != 0x01 || rx_buf_[3] != 0x30 || rx_buf_[4] > kMaxPayloadSize) {
            rx_pos_ = (byte == kStartByte) ? 1 : 0;
            if (rx_pos_ == 1) rx_buf_[0] = kStartByte;
            rx_expected_ = 0;
            return false;
        }
        rx_expected_ = kHeaderSize + rx_buf_[4] + 1;
        return false;
    }

    if (rx_expected_ > 0 && rx_pos_ == rx_expected_) {
        size_t total = rx_expected_;
        rx_pos_ = 0;
        rx_expected_ = 0;
        return processPacket(rx_buf_, total);
    }

    if (rx_pos_ >= kMaxPacketSize) {
        rx_pos_ = 0;
        rx_expected_ = 0;
    }
    return false;
}

bool MitsubishiCN105::processPacket(const uint8_t* pkt, size_t len) {
    if (len < kHeaderSize + 1) return false;
    uint8_t expected_cs = computeChecksum(pkt, len - 1);
    if (pkt[len - 1] != expected_cs) return false;

    missed_polls_ = 0;
    uint8_t type = pkt[1];
    const uint8_t* p = pkt + kHeaderSize;
    uint8_t payload_len = pkt[4];

    if (type == kTypeConnectAck) {
        state_.connected = true;
        return true;
    }

    if (type == kTypeInfoRes && payload_len >= 12) {
        state_.connected = true;
        if (p[0] == 0x02) {
            state_.power = (p[3] != 0x00);
            HvacMode decoded = decodeMode(p[4]);
            last_active_mode_ = decoded;
            state_.mode = state_.power ? decoded : HvacMode::Off;
            if (p[11] != 0x00) {
                half_degree_mode_ = true;
                state_.target_temp_c = static_cast<float>(static_cast<int>(p[11]) - 128) / 2.0f;
            } else {
                half_degree_mode_ = false;
                state_.target_temp_c = static_cast<float>(31 - p[5]);
            }
            state_.fan = decodeFan(p[6]);
            state_.vane = decodeVane(p[7]);
            return true;
        }
        if (p[0] == 0x03) {
            if (p[6] != 0x00) {
                state_.room_temp_c = static_cast<float>(static_cast<int>(p[6]) - 128) / 2.0f;
            } else {
                state_.room_temp_c = static_cast<float>(10 + p[3]);
            }
            return true;
        }
    }

    if (type == kTypeSetAck) {
        state_.connected = true;
        return true;
    }
    return false;
}

uint8_t MitsubishiCN105::encodeMode(HvacMode mode) {
    switch (mode) {
        case HvacMode::Heat: return 0x01;
        case HvacMode::Dry: return 0x02;
        case HvacMode::Cool: return 0x03;
        case HvacMode::Fan: return 0x07;
        case HvacMode::Auto: return 0x08;
        case HvacMode::Off: return 0x03;
    }
    return 0x03;
}

HvacMode MitsubishiCN105::decodeMode(uint8_t raw) {
    // Indoor units equipped with the i-See 3D sensor add 0x08 to the mode byte
    if (raw > 0x08) {
        raw = static_cast<uint8_t>(raw - 0x08);
    }
    switch (raw) {
        case 0x01: return HvacMode::Heat;
        case 0x02: return HvacMode::Dry;
        case 0x03: return HvacMode::Cool;
        case 0x07: return HvacMode::Fan;
        case 0x08: return HvacMode::Auto;
        default: return HvacMode::Auto;
    }
}

uint8_t MitsubishiCN105::encodeFan(HvacFan fan) {
    switch (fan) {
        case HvacFan::Auto: return 0x00;
        case HvacFan::Quiet: return 0x01;
        case HvacFan::Low: return 0x02;
        case HvacFan::Medium: return 0x03;
        case HvacFan::High: return 0x05;
        case HvacFan::Turbo: return 0x06;
    }
    return 0x00;
}

HvacFan MitsubishiCN105::decodeFan(uint8_t raw) {
    switch (raw) {
        case 0x00: return HvacFan::Auto;
        case 0x01: return HvacFan::Quiet;
        case 0x02: return HvacFan::Low;
        case 0x03: return HvacFan::Medium;
        case 0x05: return HvacFan::High;
        case 0x06: return HvacFan::Turbo;
        default: return HvacFan::Auto;
    }
}

uint8_t MitsubishiCN105::encodeVane(HvacVane vane) {
    switch (vane) {
        case HvacVane::Auto: return 0x00;
        case HvacVane::Pos1: return 0x01;
        case HvacVane::Pos2: return 0x02;
        case HvacVane::Pos3: return 0x03;
        case HvacVane::Pos4: return 0x04;
        case HvacVane::Pos5: return 0x05;
        case HvacVane::Swing: return 0x07;
    }
    return 0x00;
}

HvacVane MitsubishiCN105::decodeVane(uint8_t raw) {
    switch (raw) {
        case 0x00: return HvacVane::Auto;
        case 0x01: return HvacVane::Pos1;
        case 0x02: return HvacVane::Pos2;
        case 0x03: return HvacVane::Pos3;
        case 0x04: return HvacVane::Pos4;
        case 0x05: return HvacVane::Pos5;
        case 0x07: return HvacVane::Swing;
        default: return HvacVane::Auto;
    }
}

}  // namespace spirat
