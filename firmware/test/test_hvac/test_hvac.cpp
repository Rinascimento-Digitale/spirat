#include <unity.h>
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

void test_cn105_parse_settings_and_room_temp() {
    MitsubishiCN105 drv;

    uint8_t settings_pkt[22]{};
    settings_pkt[0] = 0xFC;
    settings_pkt[1] = 0x62;
    settings_pkt[2] = 0x01;
    settings_pkt[3] = 0x30;
    settings_pkt[4] = 0x10;
    settings_pkt[5 + 0] = 0x02;
    settings_pkt[5 + 3] = 0x01;
    settings_pkt[5 + 4] = 0x03;
    settings_pkt[5 + 5] = 0x07;
    settings_pkt[5 + 6] = 0x03;
    settings_pkt[5 + 7] = 0x07;
    settings_pkt[5 + 11] = 128 + 47;  // 23.5C
    settings_pkt[21] = MitsubishiCN105::computeChecksum(settings_pkt, 21);

    bool parsed = false;
    for (uint8_t b : settings_pkt) parsed = drv.feedByte(b);
    TEST_ASSERT_TRUE(parsed);
    TEST_ASSERT_TRUE(drv.state().connected);
    TEST_ASSERT_EQUAL(HvacMode::Cool, drv.state().mode);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 23.5f, drv.state().target_temp_c);

    uint8_t room_pkt[22]{};
    room_pkt[0] = 0xFC;
    room_pkt[1] = 0x62;
    room_pkt[2] = 0x01;
    room_pkt[3] = 0x30;
    room_pkt[4] = 0x10;
    room_pkt[5 + 0] = 0x03;
    room_pkt[5 + 6] = 128 + 50;  // 25.0C
    room_pkt[21] = MitsubishiCN105::computeChecksum(room_pkt, 21);

    parsed = false;
    for (uint8_t b : room_pkt) parsed = drv.feedByte(b);
    TEST_ASSERT_TRUE(parsed);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 25.0f, drv.state().room_temp_c);
}

void test_daikin_s21_parse_and_encode() {
    DaikinS21 drv;

    // G1 response: ON, HEAT ('4'), 22.0C ('@' + 8 = 'H'), FAN MEDIUM ('5')
    const uint8_t g1_payload[6] = {'G', '1', '1', '4', 'H', '5'};
    uint8_t frame[16]{};
    size_t len = DaikinS21::buildFrame(g1_payload, sizeof(g1_payload), frame, sizeof(frame));
    TEST_ASSERT_EQUAL_UINT32(9, len);

    bool parsed = false;
    for (size_t i = 0; i < len; ++i) parsed = drv.feedByte(frame[i]);
    TEST_ASSERT_TRUE(parsed);
    TEST_ASSERT_TRUE(drv.state().connected);
    TEST_ASSERT_TRUE(drv.state().power);
    TEST_ASSERT_EQUAL(HvacMode::Heat, drv.state().mode);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 22.0f, drv.state().target_temp_c);
    TEST_ASSERT_EQUAL(HvacFan::Medium, drv.state().fan);

    // SH room temp response: "542+" -> +24.5C
    const uint8_t sh_payload[6] = {'S', 'H', '5', '4', '2', '+'};
    len = DaikinS21::buildFrame(sh_payload, sizeof(sh_payload), frame, sizeof(frame));
    parsed = false;
    for (size_t i = 0; i < len; ++i) parsed = drv.feedByte(frame[i]);
    TEST_ASSERT_TRUE(parsed);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 24.5f, drv.state().room_temp_c);
}

void test_midea_uart_parse_and_encode() {
    MideaUart drv;

    // Build a valid 0xC0 status response (24 bytes): ON, COOL (2), 23.5C (7 + 0x10), FAN HIGH (80), SWING (0x3C), room 26.0C (50 + 52 = 102)
    uint8_t frame[24]{};
    frame[0] = MideaUart::kSyncByte;
    frame[1] = 23;
    frame[2] = MideaUart::kApplianceAC;
    frame[10 + 0] = 0xC0;
    frame[10 + 1] = 0x01;
    frame[10 + 2] = static_cast<uint8_t>((2 << 5) | 0x10 | 7);  // COOL, 23.5C
    frame[10 + 3] = 80;                                         // HIGH
    frame[10 + 7] = 0x3C;                                       // SWING
    frame[10 + 11] = 102;                                       // 26.0C
    frame[23] = MideaUart::computeChecksum(frame, 23);

    bool parsed = false;
    for (uint8_t b : frame) parsed = drv.feedByte(b);
    TEST_ASSERT_TRUE(parsed);
    TEST_ASSERT_TRUE(drv.state().connected);
    TEST_ASSERT_TRUE(drv.state().power);
    TEST_ASSERT_EQUAL(HvacMode::Cool, drv.state().mode);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 23.5f, drv.state().target_temp_c);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 26.0f, drv.state().room_temp_c);
    TEST_ASSERT_EQUAL(HvacFan::High, drv.state().fan);
    TEST_ASSERT_EQUAL(HvacVane::Swing, drv.state().vane);

    // Encode set frame and verify checksum
    HvacCommand cmd;
    cmd.has_mode = true;
    cmd.mode = HvacMode::Heat;
    cmd.has_target_temp = true;
    cmd.target_temp_c = 21.0f;
    uint8_t out[40]{};
    size_t len = MideaUart::buildSetFrame(drv.state(), cmd, out, sizeof(out));
    TEST_ASSERT_EQUAL_UINT32(36, len);
    TEST_ASSERT_EQUAL_HEX8(MideaUart::computeChecksum(out, 35), out[35]);
}

void test_driver_registry_and_demo_driver() {
    size_t count = 0;
    const char* const* list = supportedDrivers(count);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(4, count);
    TEST_ASSERT_NOT_NULL(list);

    auto m = createDriver("mitsubishi_cn105");
    TEST_ASSERT_NOT_NULL(m.get());
    TEST_ASSERT_EQUAL_UINT32(2400, m->serialConfig().baud);

    auto d = createDriver("daikin_s21");
    TEST_ASSERT_NOT_NULL(d.get());
    TEST_ASSERT_EQUAL_UINT8(2, d->serialConfig().stop_bits);

    auto mid = createDriver("midea_uart");
    TEST_ASSERT_NOT_NULL(mid.get());
    TEST_ASSERT_EQUAL_UINT32(9600, mid->serialConfig().baud);

    auto demo = createDriver("demo");
    TEST_ASSERT_NOT_NULL(demo.get());
    HvacCommand cmd;
    cmd.has_mode = true;
    cmd.mode = HvacMode::Heat;
    cmd.has_target_temp = true;
    cmd.target_temp_c = 24.0f;
    TEST_ASSERT_TRUE(demo->applyCommand(cmd));
    TEST_ASSERT_EQUAL(HvacMode::Heat, demo->state().mode);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 24.0f, demo->state().target_temp_c);

    TEST_ASSERT_NULL(createDriver("nonexistent_brand").get());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_cn105_connect_packet);
    RUN_TEST(test_cn105_parse_settings_and_room_temp);
    RUN_TEST(test_daikin_s21_parse_and_encode);
    RUN_TEST(test_midea_uart_parse_and_encode);
    RUN_TEST(test_driver_registry_and_demo_driver);
    return UNITY_END();
}
