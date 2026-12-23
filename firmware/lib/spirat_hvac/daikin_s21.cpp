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
    if (sum == kStx || sum == kEtx) {
        sum = static_cast<uint8_t>(sum + 2);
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
    size_t max_len,
    HvacMode fallback_mode
) {
    bool target_power = current.power;
    HvacMode active_mode = (current.mode != HvacMode::Off) ? current.mode : fallback_mode;
    float target_temp = current.target_temp_c;
    HvacFan target_fan = current.fan;

    if (cmd.has_mode) {
        if (cmd.mode == HvacMode::Off) {
            target_power = false;
        } else {
            target_power = true;
            active_mode = cmd.mode;
        }
    }
    if (cmd.has_power) target_power = cmd.power;

    float min_t = (active_mode == HvacMode::Heat) ? 10.0f : 18.0f;
    float max_t = (active_mode == HvacMode::Heat) ? 30.0f : 32.0f;
    if (cmd.has_target_temp) target_temp = std::clamp(cmd.target_temp_c, min_t, max_t);
    target_temp = std::clamp(target_temp, 10.0f, 32.0f);
    if (cmd.has_fan) target_fan = cmd.fan;

    // Daikin S21 setpoint byte: 28 + round(temp_c * 2)  (e.g. 18.0C -> 64 = '@', 10.0C -> 48 = '0')
    uint8_t sp_byte = static_cast<uint8_t>(28 + static_cast<int>(std::lround(target_temp * 2.0f)));
    uint8_t payload[6] = {
        'D',
        '1',
        static_cast<uint8_t>(target_power ? '1' : '0'),
        encodeMode(active_mode),
        sp_byte,
        encodeFan(target_fan),
    };
    return buildFrame(payload, sizeof(payload), out, max_len);
}

size_t DaikinS21::buildSetD5Frame(HvacVane vane, uint8_t* out, size_t max_len) {
    bool swing_v = (vane == HvacVane::Swing);
    uint8_t payload[6] = {
        'D',
        '5',
        static_cast<uint8_t>(swing_v ? '1' : '0'),
        static_cast<uint8_t>(swing_v ? '?' : '0'),
        '0',
        '0',
    };
    return buildFrame(payload, sizeof(payload), out, max_len);
}

void DaikinS21::flushPendingOrSend(const uint8_t* frame, size_t len, BusPhase next_phase) {
    phase_ = next_phase;
    if (write_fn_ && len > 0) {
        write_fn_(frame, len);
    }
}

bool DaikinS21::applyCommand(const HvacCommand& cmd) {
    bool need_d1 = cmd.has_power || cmd.has_mode || cmd.has_target_temp || cmd.has_fan;
    bool need_d5 = cmd.has_vane;
    if (!need_d1 && !need_d5) return false;

    if (need_d1) {
        d1_len_ = buildSetD1Frame(state_, cmd, d1_frame_, sizeof(d1_frame_), last_active_mode_);
        if (d1_len_ == 0) return false;
        pending_d1_ = true;
    }
    if (need_d5) {
        d5_len_ = buildSetD5Frame(cmd.vane, d5_frame_, sizeof(d5_frame_));
        if (d5_len_ == 0) return false;
        pending_d5_ = true;
    }

    // Optimistic state update so back-to-back commands compose cleanly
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
        float min_t = (last_active_mode_ == HvacMode::Heat) ? 10.0f : 18.0f;
        float max_t = (last_active_mode_ == HvacMode::Heat) ? 30.0f : 32.0f;
        state_.target_temp_c = std::clamp(cmd.target_temp_c, min_t, max_t);
    }
    if (cmd.has_fan) state_.fan = cmd.fan;
    if (cmd.has_vane) state_.vane = cmd.vane;

    // Transmit immediately only if the half-duplex S21 bus is idle; otherwise queued for next ACK/poll
    if (phase_ == BusPhase::Idle) {
        if (pending_d1_) {
            pending_d1_ = false;
            flushPendingOrSend(d1_frame_, d1_len_, BusPhase::WaitSetAck);
        } else if (pending_d5_) {
            pending_d5_ = false;
            flushPendingOrSend(d5_frame_, d5_len_, BusPhase::WaitSetAck);
        }
    }
    return true;
}

void DaikinS21::poll(uint32_t step) {
    // Recover from timed-out transaction on each poll tick
    if (phase_ != BusPhase::Idle) {
        phase_ = BusPhase::Idle;
        in_frame_ = false;
        rx_pos_ = 0;
    }
    if (state_.connected && ++missed_polls_ > kMaxMissedPolls) {
        state_.connected = false;
    }

    if (pending_d1_) {
        pending_d1_ = false;
        flushPendingOrSend(d1_frame_, d1_len_, BusPhase::WaitSetAck);
        return;
    }
    if (pending_d5_) {
        pending_d5_ = false;
        flushPendingOrSend(d5_frame_, d5_len_, BusPhase::WaitSetAck);
        return;
    }

    static constexpr uint8_t kQueries[4][2] = {
        {'F', '1'},
        {'F', '5'},
        {'R', 'H'},
        {'F', '9'},
    };
    uint8_t frame[kMaxFrameSize];
    const uint8_t* req = kQueries[step % 4];
    size_t len = buildFrame(req, 2, frame, sizeof(frame));
    flushPendingOrSend(frame, len, BusPhase::WaitQueryAck);
}

bool DaikinS21::feedByte(uint8_t byte) {
    if (!in_frame_) {
        if (byte == kAck) {
            missed_polls_ = 0;
            if (phase_ == BusPhase::WaitQueryAck) {
                phase_ = BusPhase::WaitQueryFrame;
            } else if (phase_ == BusPhase::WaitSetAck) {
                phase_ = BusPhase::Idle;
                state_.connected = true;
                if (pending_d1_) {
                    pending_d1_ = false;
                    flushPendingOrSend(d1_frame_, d1_len_, BusPhase::WaitSetAck);
                } else if (pending_d5_) {
                    pending_d5_ = false;
                    flushPendingOrSend(d5_frame_, d5_len_, BusPhase::WaitSetAck);
                }
                return true;
            }
            return false;
        }
        if (byte == kNak) {
            phase_ = BusPhase::Idle;
            return false;
        }
        if (byte == kStx) {
            in_frame_ = true;
            rx_pos_ = 0;
        }
        return false;
    }

    if (byte == kStx) {
        // Resync on unexpected STX after mid-frame line noise
        rx_pos_ = 0;
        return false;
    }

    if (byte == kEtx) {
        in_frame_ = false;
        phase_ = BusPhase::Idle;
        if (rx_pos_ < 3) return false;
        size_t payload_len = rx_pos_ - 1;
        uint8_t expected = computeChecksum(rx_buf_, payload_len);
        if (rx_buf_[payload_len] != expected) {
            if (write_fn_) write_fn_(&kNak, 1);
            return false;
        }
        // Mandatory S21 link-layer ACK back to the indoor unit
        if (write_fn_) write_fn_(&kAck, 1);
        bool ok = processFrame(rx_buf_, payload_len);
        if (pending_d1_) {
            pending_d1_ = false;
            flushPendingOrSend(d1_frame_, d1_len_, BusPhase::WaitSetAck);
        } else if (pending_d5_) {
            pending_d5_ = false;
            flushPendingOrSend(d5_frame_, d5_len_, BusPhase::WaitSetAck);
        }
        return ok;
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
    missed_polls_ = 0;
    // G1 response: 'G' '1' power mode temp fan
    if (len >= 6 && p[0] == 'G' && p[1] == '1') {
        state_.connected = true;
        state_.power = (p[2] == '1');
        HvacMode decoded = decodeMode(p[3]);
        last_active_mode_ = decoded;
        state_.mode = state_.power ? decoded : HvacMode::Off;
        if (p[4] >= '0' && p[4] <= 'h') {
            state_.target_temp_c = static_cast<float>(static_cast<int>(p[4]) - 28) * 0.5f;
        }
        state_.fan = decodeFan(p[5]);
        return true;
    }
    // G5 swing response: 'G' '5' swing_bits ...
    if (len >= 3 && p[0] == 'G' && p[1] == '5') {
        state_.connected = true;
        state_.vane = ((p[2] & 0x01) != 0) ? HvacVane::Swing : HvacVane::Auto;
        return true;
    }
    // G9 fallback temperature response: 'G' '9' inside_byte outside_byte
    if (len >= 4 && p[0] == 'G' && p[1] == '9') {
        state_.connected = true;
        if (p[2] > 0 && p[2] != 0xFF) {
            state_.room_temp_c = static_cast<float>(static_cast<int>(p[2]) / 2 - 64);
        }
        return true;
    }
    // SH sensor response: 'S' 'H' <ones><tens><hundreds><sign>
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
        case HvacMode::Auto: return '1';
        case HvacMode::Dry: return '2';
        case HvacMode::Cool: return '3';
        case HvacMode::Heat: return '4';
        case HvacMode::Fan: return '6';
        case HvacMode::Off: return '3';
    }
    return '1';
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
