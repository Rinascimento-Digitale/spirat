#include <unity.h>
#include "mitsubishi_cn105.h"

using namespace spirat;

void test_connect_packet_matches_known_cn105_frame() {
    uint8_t pkt[16]{};
    size_t len = MitsubishiCN105::buildConnectPacket(pkt, sizeof(pkt));
    TEST_ASSERT_EQUAL_UINT32(8, len);

    const uint8_t expected[8] = {0xFC, 0x5A, 0x01, 0x30, 0x02, 0xCA, 0x01, 0xA8};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, pkt, 8);
}

void test_parse_settings_and_room_temp_responses() {
    MitsubishiCN105 drv;

    // Build a valid 0x62 settings response: ON, COOL (0x03), 23.5C (half-deg 0xAF = 128 + 47), FAN MEDIUM (0x03), VANE SWING (0x07)
    uint8_t settings_pkt[22]{};
    settings_pkt[0] = 0xFC;
    settings_pkt[1] = 0x62;
    settings_pkt[2] = 0x01;
    settings_pkt[3] = 0x30;
    settings_pkt[4] = 0x10;
    settings_pkt[5 + 0] = 0x02;  // settings
    settings_pkt[5 + 3] = 0x01;  // power ON
    settings_pkt[5 + 4] = 0x03;  // COOL
    settings_pkt[5 + 5] = 0x07;  // legacy 24C
    settings_pkt[5 + 6] = 0x03;  // MEDIUM fan
    settings_pkt[5 + 7] = 0x07;  // SWING vane
    settings_pkt[5 + 11] = 128 + 47;  // 23.5C
    settings_pkt[21] = MitsubishiCN105::computeChecksum(settings_pkt, 21);

    bool parsed = false;
    for (uint8_t b : settings_pkt) {
        parsed = drv.feedByte(b);
    }
    TEST_ASSERT_TRUE(parsed);
    TEST_ASSERT_TRUE(drv.state().connected);
    TEST_ASSERT_TRUE(drv.state().power);
    TEST_ASSERT_EQUAL(HvacMode::Cool, drv.state().mode);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 23.5f, drv.state().target_temp_c);
    TEST_ASSERT_EQUAL(HvacFan::Medium, drv.state().fan);
    TEST_ASSERT_EQUAL(HvacVane::Swing, drv.state().vane);

    // Build a valid 0x62 room temp response: 25.0C (half-deg 128 + 50 = 178)
    uint8_t room_pkt[22]{};
    room_pkt[0] = 0xFC;
    room_pkt[1] = 0x62;
    room_pkt[2] = 0x01;
    room_pkt[3] = 0x30;
    room_pkt[4] = 0x10;
    room_pkt[5 + 0] = 0x03;
    room_pkt[5 + 6] = 128 + 50;
    room_pkt[21] = MitsubishiCN105::computeChecksum(room_pkt, 21);

    parsed = false;
    for (uint8_t b : room_pkt) {
        parsed = drv.feedByte(b);
    }
    TEST_ASSERT_TRUE(parsed);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 25.0f, drv.state().room_temp_c);
}

void test_build_set_packet_sets_mask_and_checksum() {
    HvacState cur;
    cur.power = false;
    cur.mode = HvacMode::Off;

    HvacCommand cmd;
    cmd.has_mode = true;
    cmd.mode = HvacMode::Heat;
    cmd.has_target_temp = true;
    cmd.target_temp_c = 21.5f;
    cmd.has_fan = true;
    cmd.fan = HvacFan::Quiet;

    uint8_t pkt[22]{};
    size_t len = MitsubishiCN105::buildSetPacket(cur, cmd, pkt, sizeof(pkt));
    TEST_ASSERT_EQUAL_UINT32(22, len);
    TEST_ASSERT_EQUAL_HEX8(0x41, pkt[1]);
    TEST_ASSERT_EQUAL_HEX8(0x01 | 0x02 | 0x04 | 0x08, pkt[5 + 1]);
    TEST_ASSERT_EQUAL_HEX8(0x01, pkt[5 + 3]);  // power ON
    TEST_ASSERT_EQUAL_HEX8(0x01, pkt[5 + 4]);  // HEAT
    TEST_ASSERT_EQUAL_HEX8(0x01, pkt[5 + 6]);  // QUIET
    TEST_ASSERT_EQUAL_HEX8(128 + 43, pkt[5 + 14]);  // 21.5C
    TEST_ASSERT_EQUAL_HEX8(MitsubishiCN105::computeChecksum(pkt, 21), pkt[21]);
}

void test_corrupted_checksum_is_rejected() {
    MitsubishiCN105 drv;
    uint8_t pkt[8] = {0xFC, 0x7A, 0x01, 0x30, 0x00, 0x00, 0x00, 0x00};
    pkt[4] = 0x02;
    pkt[7] = 0xFF;  // intentionally wrong checksum

    bool parsed = false;
    for (uint8_t b : pkt) {
        parsed = drv.feedByte(b);
    }
    TEST_ASSERT_FALSE(parsed);
    TEST_ASSERT_FALSE(drv.state().connected);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_connect_packet_matches_known_cn105_frame);
    RUN_TEST(test_parse_settings_and_room_temp_responses);
    RUN_TEST(test_build_set_packet_sets_mask_and_checksum);
    RUN_TEST(test_corrupted_checksum_is_rejected);
    return UNITY_END();
}
