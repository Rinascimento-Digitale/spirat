#include "daikin_s21.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace spirat {

DaikinS21::DaikinS21(WriteFn write_fn) : write_fn_(std::move(write_fn)) {}

uint8_t DaikinS21::computeChecksum(const uint8_t* payload, size_t len) {
    uint8_t sum = 0;
    for (size_t i = 0; i < len; ++i) {
        sum = static_cast<uint8_t>(sum + payload[i]);
    }
    // S21 avoids colliding checksum with ETX (0x03)
    if (sum == kEtx) {
        sum = 0x05;
    }
    return sum;
}

size_t DaikinS21::buildFrame(const uint8_t* payload, size_t payload_len, uint8_t* out, size_t max_len) {
    size_t total = payload_len + 3;
    if (max_len < total) return 0;
    out[0] = kStx;
    std::memcpy(out + 1, payload, payload_len);
    out[1 + payload_len] = computeChecksum(payload, payload_len);
    out[2 + payload_len] = kEtx;
    return total;
}

size_t DaikinS21::buildSetD1Frame(
    const HvacState& current,
    const HvacCommand& cmd,
    uint8_t* out,
    size_t max_len
) {
    bool target_power = current.power;
    HvacMode target_mode = current.mode;
    float target_temp = current.target_temp_c;
    HvacFan target_fan = current.fan;

    if (cmd.has_mode) {
        if (cmd.mode == HvacMode::Off) {
            target_power = false;
        } else {
            target_power = true;
            target_mode = cmd.mode;
        }
    }
    if (cmd.has_power) target_power = cmd.power;
    if (cmd.has_target_temp) target_temp = std::clamp(cmd.target_temp_c, 18.0f, 30.0f);
    if (cmd.has_fan) target_fan = cmd.fan;

    // S21 temp encoding: '@' (0x40) + (temp_c - 18) * 2
    int steps = static_cast<int>(std::lround((std::clamp(target_temp, 18.0f, 30.0f) - 18.0f) * 2.0f));
    uint8_t payload[6] = {
        'D',
        '1',
        static_cast<uint8_t>(target_power ? '1' : '0'),
        encodeMode(target_mode),
        static_cast<uint8_t>('@' + steps),
        encodeFan(target_fan),
    };
    return buildFrame(payload, sizeof(payload), out, max_len);
}

bool DaikinS21::applyCommand(const HvacCommand& cmd) {
    uint8_t frame[kMaxFrameSize];
    size_t len = buildSetD1Frame(state_, cmd, frame, sizeof(frame));
    if (len == 0) return false;
    if (write_fn_) write_fn_(frame, len);
    return true;
}

void DaikinS21::poll(uint32_t step) {
    uint8_t frame[kMaxFrameSize];
    const uint8_t req_f1[2] = {'F', '1'};
    const uint8_t req_rh[2] = {'R', 'H'};
    const uint8_t* req = ((step % 2) == 0) ? req_f1 : req_rh;
    size_t len = buildFrame(req, 2, frame, sizeof(frame));
    if (write_fn_ && len > 0) write_fn_(frame, len);
}

bool DaikinS21::feedByte(uint8_t byte) {
    if (!in_frame_) {
        if (byte == kStx) {
            in_frame_ = true;
            rx_pos_ = 0;
        }
        return false;
    }

    if (byte == kEtx) {
        in_frame_ = false;
        if (rx_pos_ < 3) return false;
        size_t payload_len = rx_pos_ - 1;
        uint8_t expected = computeChecksum(rx_buf_, payload_len);
        if (rx_buf_[payload_len] != expected) return false;
        return processFrame(rx_buf_, payload_len);
    }

    if (rx_pos_ < kMaxFrameSize) {
        rx_buf_[rx_pos_++] = byte;
    } else {
        in_frame_ = false;
        rx_pos_ = 0;
    }
    return false;
}

bool DaikinS21::processFrame(const uint8_t* p, size_t len) {
    // G1 response: 'G' '1' power mode temp fan
    if (len >= 6 && p[0] == 'G' && p[1] == '1') {
        state_.connected = true;
        state_.power = (p[2] == '1');
        state_.mode = state_.power ? decodeMode(p[3]) : HvacMode::Off;
        if (p[4] >= '@') {
            state_.target_temp_c = 18.0f + static_cast<float>(p[4] - '@') / 2.0f;
        }
        state_.fan = decodeFan(p[5]);
        return true;
    }
    // SH response: 'S' 'H' + 4 ASCII digits reversed (e.g. "052+" -> +25.0C)
    if (len >= 6 && p[0] == 'S' && p[1] == 'H') {
        state_.connected = true;
        int tenths = (p[2] - '0') + (p[3] - '0') * 10 + (p[4] - '0') * 100;
        float val = static_cast<float>(tenths) / 10.0f;
        if (p[5] == '-') val = -val;
        state_.room_temp_c = val;
        return true;
    }
    return false;
}

uint8_t DaikinS21::encodeMode(HvacMode mode) {
    switch (mode) {
        case HvacMode::Auto: return '0';
        case HvacMode::Dry: return '2';
        case HvacMode::Cool: return '3';
        case HvacMode::Heat: return '4';
        case HvacMode::Fan: return '6';
        case HvacMode::Off: return '3';
    }
    return '0';
}

HvacMode DaikinS21::decodeMode(uint8_t raw) {
    switch (raw) {
        case '0':
        case '1': return HvacMode::Auto;
        case '2': return HvacMode::Dry;
        case '3': return HvacMode::Cool;
        case '4': return HvacMode::Heat;
        case '6': return HvacMode::Fan;
        default: return HvacMode::Auto;
    }
}

uint8_t DaikinS21::encodeFan(HvacFan fan) {
    switch (fan) {
        case HvacFan::Auto: return 'A';
        case HvacFan::Quiet: return 'B';
        case HvacFan::Low: return '3';
        case HvacFan::Medium: return '5';
        case HvacFan::High: return '6';
        case HvacFan::Turbo: return '7';
    }
    return 'A';
}

HvacFan DaikinS21::decodeFan(uint8_t raw) {
    switch (raw) {
        case 'A': return HvacFan::Auto;
        case 'B': return HvacFan::Quiet;
        case '3':
        case '4': return HvacFan::Low;
        case '5': return HvacFan::Medium;
        case '6': return HvacFan::High;
        case '7': return HvacFan::Turbo;
        default: return HvacFan::Auto;
    }
}

}  // namespace spirat
