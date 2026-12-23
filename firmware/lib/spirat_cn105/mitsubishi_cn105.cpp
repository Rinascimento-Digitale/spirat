#include "mitsubishi_cn105.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace spirat {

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
    size_t max_len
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
    p[0] = 0x01;  // Set settings subcommand

    uint8_t mask = 0x00;
    bool target_power = current.power;
    HvacMode target_mode = current.mode;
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
            target_mode = cmd.mode;
        }
    }
    if (cmd.has_power) {
        mask |= 0x01;
        target_power = cmd.power;
    }
    if (cmd.has_target_temp) {
        mask |= 0x04;
        target_temp = std::clamp(cmd.target_temp_c, 16.0f, 31.0f);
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
    p[4] = encodeMode(target_mode);
    int rounded_temp = static_cast<int>(std::lround(std::clamp(target_temp, 16.0f, 31.0f)));
    p[5] = static_cast<uint8_t>(31 - rounded_temp);
    p[6] = encodeFan(target_fan);
    p[7] = encodeVane(target_vane);
    // Half-degree extension used by newer Mitsubishi indoor units
    p[14] = static_cast<uint8_t>(0x80 + static_cast<int>(std::lround(target_temp * 2.0f)));

    out[kLen - 1] = computeChecksum(out, kLen - 1);
    return kLen;
}

bool MitsubishiCN105::applyCommand(const HvacCommand& cmd) {
    uint8_t pkt[kMaxPacketSize];
    size_t len = buildSetPacket(state_, cmd, pkt, sizeof(pkt));
    if (len == 0) return false;
    if (write_fn_) {
        write_fn_(pkt, len);
    }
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

bool MitsubishiCN105::feedByte(uint8_t byte) {
    if (rx_pos_ == 0) {
        if (byte != kStartByte) return false;
        rx_buf_[rx_pos_++] = byte;
        rx_expected_ = 0;
        return false;
    }

    rx_buf_[rx_pos_++] = byte;

    if (rx_pos_ == kHeaderSize) {
        uint8_t payload_len = rx_buf_[4];
        if (payload_len > kMaxPayloadSize) {
            rx_pos_ = 0;
            return false;
        }
        rx_expected_ = kHeaderSize + payload_len + 1;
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
            state_.mode = state_.power ? decodeMode(p[4]) : HvacMode::Off;
            if (p[11] != 0x00) {
                state_.target_temp_c = static_cast<float>(p[11] - 128) / 2.0f;
            } else {
                state_.target_temp_c = static_cast<float>(31 - p[5]);
            }
            state_.fan = decodeFan(p[6]);
            state_.vane = decodeVane(p[7]);
            return true;
        }
        if (p[0] == 0x03) {
            if (p[6] != 0x00) {
                state_.room_temp_c = static_cast<float>(p[6] - 128) / 2.0f;
            } else {
                state_.room_temp_c = static_cast<float>(10 + p[3]);
            }
            return true;
        }
    }

    return type == kTypeSetAck;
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
