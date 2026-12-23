#include <unity.h>
#include <vector>
#include "hvac_driver.h"
#include "mitsubishi_cn105.h"
#include "daikin_s21.h"
#include "midea_uart.h"

using namespace spirat;

void test_cn105_connect_packet() {
    uint8_t pkt[16]{};
    size_t len = MitsubishiCN105::buildConnectPacket(pkt, sizeof(pkt));
    TEST_ASSERT_EQUAL_UINT32(8, len);
    const uint8_t expected[8] = {0xFC, 0x5A, 0x01, 0x30, 0x02, 0xCA, 0x01, 0xA8};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, pkt, 8);
}

void test_cn105_isee_mode_optimistic_state_and_timeout() {
    std::vector<uint8_t> last_tx;
    MitsubishiCN105 drv([&](const uint8_t* data, size_t len) {
        last_tx.assign(data, data + len);
    });

    // Settings packet with i-See flag enabled: power OFF (0x00), HEAT+iSee (0x01 + 0x08 = 0x09), 21.5C
    uint8_t settings_pkt[22]{};
    settings_pkt[0] = 0xFC;
    settings_pkt[1] = 0x62;
    settings_pkt[2] = 0x01;
    settings_pkt[3] = 0x30;
    settings_pkt[4] = 0x10;
    settings_pkt[5 + 0] = 0x02;
    settings_pkt[5 + 3] = 0x00;  // OFF
    settings_pkt[5 + 4] = 0x09;  // HEAT + i-See (0x08)
    settings_pkt[5 + 11] = 128 + 43;  // 21.5C
    settings_pkt[21] = MitsubishiCN105::computeChecksum(settings_pkt, 21);

    bool parsed = false;
    for (uint8_t b : settings_pkt) parsed = drv.feedByte(b);
    TEST_ASSERT_TRUE(parsed);
    TEST_ASSERT_TRUE(drv.state().connected);
    TEST_ASSERT_FALSE(drv.state().power);
    TEST_ASSERT_EQUAL(HvacMode::Off, drv.state().mode);

    // Turning power ON without specifying mode must preserve HEAT (0x01), not fall back to COOL!
    HvacCommand pwr_on;
    pwr_on.has_power = true;
    pwr_on.power = true;
    TEST_ASSERT_TRUE(drv.applyCommand(pwr_on));
    TEST_ASSERT_TRUE(drv.state().power);
    TEST_ASSERT_EQUAL(HvacMode::Heat, drv.state().mode);
    TEST_ASSERT_EQUAL_HEX8(0x01, last_tx[5 + 4]);  // HEAT preserved in TX frame

    // Missed polls should drop connected -> false and trigger reconnect
    for (uint32_t i = 0; i <= MitsubishiCN105::kMaxMissedPolls + 1; ++i) {
        drv.poll(i);
    }
    TEST_ASSERT_FALSE(drv.state().connected);
}

void test_daikin_s21_ack_handshake_low_heat_and_swing() {
    std::vector<uint8_t> tx_bytes;
    DaikinS21 drv([&](const uint8_t* data, size_t len) {
        tx_bytes.insert(tx_bytes.end(), data, data + len);
    });

    // G1 response: ON, HEAT ('4'), 15.0C (28 + 30 = 58 = ':'), FAN QUIET ('B')
    const uint8_t g1_payload[6] = {'G', '1', '1', '4', ':', 'B'};
    uint8_t frame[16]{};
    size_t len = DaikinS21::buildFrame(g1_payload, sizeof(g1_payload), frame, sizeof(frame));
    TEST_ASSERT_EQUAL_UINT32(9, len);

    bool parsed = false;
    for (size_t i = 0; i < len; ++i) parsed = drv.feedByte(frame[i]);
    TEST_ASSERT_TRUE(parsed);
    // Driver MUST transmit S21 ACK (0x06) immediately upon valid ETX
    TEST_ASSERT_EQUAL_UINT32(1, tx_bytes.size());
    TEST_ASSERT_EQUAL_HEX8(DaikinS21::kAck, tx_bytes[0]);
    TEST_ASSERT_EQUAL(HvacMode::Heat, drv.state().mode);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 15.0f, drv.state().target_temp_c);
    TEST_ASSERT_EQUAL(HvacFan::Quiet, drv.state().fan);

    // Swing command D5
    tx_bytes.clear();
    HvacCommand swing_cmd;
    swing_cmd.has_vane = true;
    swing_cmd.vane = HvacVane::Swing;
    TEST_ASSERT_TRUE(drv.applyCommand(swing_cmd));
    TEST_ASSERT_EQUAL(HvacVane::Swing, drv.state().vane);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(9, tx_bytes.size());
    TEST_ASSERT_EQUAL_HEX8('D', tx_bytes[1]);
    TEST_ASSERT_EQUAL_HEX8('5', tx_bytes[2]);
}

void test_midea_uart_crc8_sync_and_subzero_temp() {
    MideaUart drv;

    // Verify query frame includes OFFSET_SYNC (out[1] ^ out[2]), CRC8, and CS
    uint8_t q[40]{};
    size_t qlen = MideaUart::buildQueryFrame(q, sizeof(q), 0x07);
    TEST_ASSERT_EQUAL_UINT32(34, qlen);
    TEST_ASSERT_EQUAL_HEX8(q[1] ^ q[2], q[3]);
    TEST_ASSERT_EQUAL_HEX8(MideaUart::computeCrc8(q + 10, 22), q[32]);
    TEST_ASSERT_EQUAL_HEX8(MideaUart::computeChecksum(q, 33), q[33]);

    // Build a valid 36-byte 0xC0 status response: ON, HEAT (4), 16.0C via body[13]=4 (4+12=16C), room -2.5C (body[11]=45)
    uint8_t frame[36]{};
    frame[0] = MideaUart::kSyncByte;
    frame[1] = 35;
    frame[2] = MideaUart::kApplianceAC;
    frame[3] = static_cast<uint8_t>(frame[1] ^ frame[2]);
    uint8_t* body = frame + 10;
    body[0] = 0xC0;
    body[1] = 0x01;
    body[2] = static_cast<uint8_t>((4 << 5) | 1);  // HEAT
    body[3] = 80;                                  // HIGH
    body[7] = 0x3C;                                // SWING
    body[11] = 45;                                 // (45 - 50) * 0.5 = -2.5C
    body[13] = 4;                                  // 4 + 12 = 16.0C extended setpoint
    body[24] = MideaUart::computeCrc8(body, 24);
    frame[35] = MideaUart::computeChecksum(frame, 35);

    bool parsed = false;
    for (uint8_t b : frame) parsed = drv.feedByte(b);
    TEST_ASSERT_TRUE(parsed);
    TEST_ASSERT_TRUE(drv.state().connected);
    TEST_ASSERT_EQUAL(HvacMode::Heat, drv.state().mode);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 16.0f, drv.state().target_temp_c);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -2.5f, drv.state().room_temp_c);

    // Verify set frame sets confirm bit 0x02, 0x7F timers, CRC8, and CS
    HvacCommand cmd;
    cmd.has_target_temp = true;
    cmd.target_temp_c = 22.5f;
    uint8_t set_out[40]{};
    size_t slen = MideaUart::buildSetFrame(drv.state(), cmd, set_out, sizeof(set_out), HvacMode::Heat);
    TEST_ASSERT_EQUAL_UINT32(36, slen);
    TEST_ASSERT_EQUAL_HEX8(0x03, set_out[10 + 1]);  // 0x02 confirm | 0x01 power
    TEST_ASSERT_EQUAL_HEX8(0x7F, set_out[10 + 4]);
    TEST_ASSERT_EQUAL_HEX8(0x7F, set_out[10 + 5]);
    TEST_ASSERT_EQUAL_HEX8(MideaUart::computeCrc8(set_out + 10, 24), set_out[34]);
    TEST_ASSERT_EQUAL_HEX8(MideaUart::computeChecksum(set_out, 35), set_out[35]);
}

void test_driver_registry_and_demo_driver() {
    size_t count = 0;
    const char* const* list = supportedDrivers(count);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(4, count);
    TEST_ASSERT_NOT_NULL(list);

    auto demo = createDriver("demo");
    TEST_ASSERT_NOT_NULL(demo.get());
    HvacCommand empty_cmd;
    TEST_ASSERT_FALSE(demo->applyCommand(empty_cmd));

    HvacCommand heat_cmd;
    heat_cmd.has_mode = true;
    heat_cmd.mode = HvacMode::Heat;
    TEST_ASSERT_TRUE(demo->applyCommand(heat_cmd));

    HvacCommand off_cmd;
    off_cmd.has_power = true;
    off_cmd.power = false;
    TEST_ASSERT_TRUE(demo->applyCommand(off_cmd));
    TEST_ASSERT_EQUAL(HvacMode::Off, demo->state().mode);

    HvacCommand on_cmd;
    on_cmd.has_power = true;
    on_cmd.power = true;
    TEST_ASSERT_TRUE(demo->applyCommand(on_cmd));
    TEST_ASSERT_EQUAL(HvacMode::Heat, demo->state().mode);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_cn105_connect_packet);
    RUN_TEST(test_cn105_isee_mode_optimistic_state_and_timeout);
    RUN_TEST(test_daikin_s21_ack_handshake_low_heat_and_swing);
    RUN_TEST(test_midea_uart_crc8_sync_and_subzero_temp);
    RUN_TEST(test_driver_registry_and_demo_driver);
    return UNITY_END();
}
