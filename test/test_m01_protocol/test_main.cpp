// Unit tests for lib/M01Protocol. Run on the PC: pio test -e native
#include <unity.h>

#include <string.h>

#include "M01Protocol.h"

using namespace m01;

static void feedAll(Parser& p, const uint8_t* bytes, size_t n) {
    for (size_t i = 0; i < n; ++i) p.feed(bytes[i]);
}

// Example measurement frame: 1234 mm, aux 0x019F. Checksum filled in by setUp.
static uint8_t MEAS[13] = {0xAA, 0x80, 0x00, 0x22, 0x00, 0x04, 0x00, 0x00, 0x12, 0x34, 0x01, 0x9F, 0x00};
// Vendor examples (pages 6-8).
static const uint8_t TEMP_REPLY[9]   = {0xAA, 0x80, 0x00, 0x07, 0x00, 0x01, 0x02, 0x25, 0xAF};
static const uint8_t HWVER_REPLY[9]  = {0xAA, 0x80, 0x00, 0x0A, 0x00, 0x01, 0x25, 0x02, 0xB2};
static const uint8_t VOLT_REPLY[9]   = {0xAA, 0x80, 0x00, 0x06, 0x00, 0x01, 0x32, 0x25, 0xDE};

void setUp() { MEAS[12] = checksum(MEAS, sizeof(MEAS)); }
void tearDown() {}

// ------------------------------------------------------------- builders

void test_checksum_vendor_example() {
    TEST_ASSERT_TRUE(checksumOk(HWVER_REPLY, sizeof(HWVER_REPLY)));
    TEST_ASSERT_TRUE(checksumOk(TEMP_REPLY, sizeof(TEMP_REPLY)));
}

void test_build_read_matches_vendor_examples() {
    uint8_t out[MAX_FRAME];
    const uint8_t temp[] = {0xAA, 0x80, 0x00, 0x07, 0x87};
    TEST_ASSERT_EQUAL(5, buildRead(0, FUNC_TEMP, out));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(temp, out, 5);
    const uint8_t hw[] = {0xAA, 0x80, 0x00, 0x0A, 0x8A};
    buildRead(0, FUNC_HW_VER, out);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(hw, out, 5);
    const uint8_t status[] = {0xAA, 0x80, 0x00, 0x00, 0x80};
    buildRead(0, FUNC_STATUS, out);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(status, out, 5);
    // PoC CMD_READ_RES
    const uint8_t res[] = {0xAA, 0x80, 0x00, 0x22, 0xA2};
    buildRead(0, FUNC_MEAS_RESULT, out);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(res, out, 5);
}

void test_build_write_matches_poc_commands() {
    uint8_t out[MAX_FRAME];
    uint16_t on = 1, off = 0, zero = 0;
    const uint8_t laserOn[]  = {0xAA, 0x00, 0x01, 0xBE, 0x00, 0x01, 0x00, 0x01, 0xC1};
    const uint8_t laserOff[] = {0xAA, 0x00, 0x01, 0xBE, 0x00, 0x01, 0x00, 0x00, 0xC0};
    const uint8_t quick[]    = {0xAA, 0x00, 0x00, 0x22, 0x00, 0x01, 0x00, 0x00, 0x23};
    const uint8_t cont[]     = {0xAA, 0x00, 0x00, 0x21, 0x00, 0x01, 0x00, 0x00, 0x22};
    TEST_ASSERT_EQUAL(9, buildWrite(0, FUNC_LASER, &on, 1, out));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(laserOn, out, 9);
    buildWrite(0, FUNC_LASER, &off, 1, out);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(laserOff, out, 9);
    buildWrite(0, FUNC_MEAS_RESULT, &zero, 1, out);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(quick, out, 9);
    buildWrite(0, FUNC_MEAS_CONT, &zero, 1, out);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(cont, out, 9);
}

void test_build_write_rejects_too_long() {
    uint8_t out[MAX_FRAME];
    uint16_t words[8] = {};
    TEST_ASSERT_EQUAL(0, buildWrite(0, FUNC_LASER, words, 8, out));
}

// --------------------------------------------------------------- parser

void test_parse_measurement_frame() {
    Parser p;
    feedAll(p, MEAS, sizeof(MEAS));
    Parser::Event ev;
    TEST_ASSERT_TRUE(p.next(ev));
    TEST_ASSERT_EQUAL(Parser::EventType::FRAME, ev.type);
    TEST_ASSERT_EQUAL(13, ev.frame.len);
    Measurement m;
    TEST_ASSERT_TRUE(decodeMeasurement(ev.frame, m));
    TEST_ASSERT_EQUAL_UINT32(1234, m.distMm);
    TEST_ASSERT_EQUAL_UINT16(SIGNAL_INVALID, m.signal);  // 0x019F is not BCD
    TEST_ASSERT_EQUAL_HEX16(FUNC_MEAS_RESULT, m.func);
    TEST_ASSERT_FALSE(p.next(ev));
}

void test_parse_register_replies() {
    Parser p;
    feedAll(p, TEMP_REPLY, sizeof(TEMP_REPLY));
    feedAll(p, VOLT_REPLY, sizeof(VOLT_REPLY));
    Parser::Event ev;
    TEST_ASSERT_TRUE(p.next(ev));
    int16_t t;
    TEST_ASSERT_TRUE(decodeTemperature(ev.frame, t));
    TEST_ASSERT_EQUAL_INT16(225, t);
    TEST_ASSERT_TRUE(p.next(ev));
    uint16_t mv;
    TEST_ASSERT_TRUE(decodeVoltage(ev.frame, mv));
    TEST_ASSERT_EQUAL_UINT16(3225, mv);
}

void test_negative_temperature() {
    uint8_t f[9] = {0xAA, 0x80, 0x00, 0x07, 0x00, 0x01, 0x10, 0x15, 0x00};
    f[8] = checksum(f, 9);
    Parser p;
    feedAll(p, f, 9);
    Parser::Event ev;
    TEST_ASSERT_TRUE(p.next(ev));
    int16_t t;
    TEST_ASSERT_TRUE(decodeTemperature(ev.frame, t));
    TEST_ASSERT_EQUAL_INT16(-15, t);
}

void test_junk_before_head() {
    Parser p;
    const uint8_t junk[] = {0x00, 0x13, 0xFF};
    feedAll(p, junk, sizeof(junk));
    feedAll(p, MEAS, sizeof(MEAS));
    Parser::Event ev;
    TEST_ASSERT_TRUE(p.next(ev));
    TEST_ASSERT_EQUAL(Parser::EventType::JUNK, ev.type);
    TEST_ASSERT_EQUAL(3, ev.frame.len);
    TEST_ASSERT_TRUE(p.next(ev));
    TEST_ASSERT_EQUAL(Parser::EventType::FRAME, ev.type);
    TEST_ASSERT_EQUAL_UINT32(3, p.stats().junkBytes);
}

void test_bad_checksum_then_valid_frame() {
    uint8_t bad[sizeof(MEAS)];
    memcpy(bad, MEAS, sizeof(MEAS));
    bad[12] ^= 0x01;
    Parser p;
    feedAll(p, bad, sizeof(bad));
    feedAll(p, MEAS, sizeof(MEAS));
    Parser::Event ev;
    TEST_ASSERT_TRUE(p.next(ev));
    TEST_ASSERT_EQUAL(Parser::EventType::BAD_CHECKSUM, ev.type);
    // The bad frame's tail has no 0xAA, so it is reported as junk.
    TEST_ASSERT_TRUE(p.next(ev));
    TEST_ASSERT_EQUAL(Parser::EventType::JUNK, ev.type);
    TEST_ASSERT_TRUE(p.next(ev));
    TEST_ASSERT_EQUAL(Parser::EventType::FRAME, ev.type);
    TEST_ASSERT_EQUAL_UINT32(1, p.stats().badChecksum);
}

void test_resync_on_head_inside_lost_frame() {
    // A frame lost its tail (bytes dropped), and the next frame starts right
    // after. The parser must find the inner 0xAA and still decode the second frame.
    Parser p;
    feedAll(p, MEAS, 5);
    feedAll(p, TEMP_REPLY, sizeof(TEMP_REPLY));
    feedAll(p, MEAS, sizeof(MEAS));
    Parser::Event ev;
    bool sawTemp = false, sawMeas = false;
    while (p.next(ev)) {
        if (ev.type != Parser::EventType::FRAME) continue;
        if (ev.frame.func == FUNC_TEMP) sawTemp = true;
        if (ev.frame.func == FUNC_MEAS_RESULT) sawMeas = true;
    }
    // The broken header reads count = 0x00AA -> OVERFLOW, then the parser
    // rescans and finds the temperature frame's head.
    TEST_ASSERT_TRUE(sawTemp);
    TEST_ASSERT_TRUE(sawMeas);
}

void test_split_feed_one_byte_at_a_time() {
    Parser p;
    Parser::Event ev;
    for (size_t i = 0; i < sizeof(MEAS); ++i) {
        TEST_ASSERT_FALSE(p.next(ev));
        p.feed(MEAS[i]);
    }
    TEST_ASSERT_TRUE(p.next(ev));
    TEST_ASSERT_EQUAL(Parser::EventType::FRAME, ev.type);
}

void test_flush_reports_truncated() {
    Parser p;
    feedAll(p, MEAS, 7);
    TEST_ASSERT_TRUE(p.midFrame());
    p.flush();
    Parser::Event ev;
    TEST_ASSERT_TRUE(p.next(ev));
    TEST_ASSERT_EQUAL(Parser::EventType::TRUNCATED, ev.type);
    TEST_ASSERT_EQUAL(7, ev.frame.len);
    TEST_ASSERT_FALSE(p.midFrame());
    feedAll(p, MEAS, sizeof(MEAS));
    TEST_ASSERT_TRUE(p.next(ev));
    TEST_ASSERT_EQUAL(Parser::EventType::FRAME, ev.type);
}

void test_overflow_on_huge_count() {
    const uint8_t f[] = {0xAA, 0x80, 0x00, 0x07, 0x00, 0x40};
    Parser p;
    feedAll(p, f, sizeof(f));
    Parser::Event ev;
    TEST_ASSERT_TRUE(p.next(ev));
    TEST_ASSERT_EQUAL(Parser::EventType::OVERFLOW, ev.type);
    TEST_ASSERT_FALSE(p.midFrame());
}

void test_continuous_echo_is_ack_not_measurement() {
    // Observed on hardware right after the continuous start command.
    const uint8_t echo[] = {0xAA, 0x00, 0x00, 0x21, 0x00, 0x01, 0x00, 0x00, 0x22};
    Parser p;
    feedAll(p, echo, sizeof(echo));
    Parser::Event ev;
    TEST_ASSERT_TRUE(p.next(ev));
    TEST_ASSERT_EQUAL(Parser::EventType::FRAME, ev.type);
    TEST_ASSERT_TRUE(isWriteEcho(ev.frame));
    Measurement m;
    TEST_ASSERT_FALSE(decodeMeasurement(ev.frame, m));
    // Register replies and measurement results are not echoes.
    Parser p2;
    feedAll(p2, TEMP_REPLY, sizeof(TEMP_REPLY));
    feedAll(p2, MEAS, sizeof(MEAS));
    TEST_ASSERT_TRUE(p2.next(ev));
    TEST_ASSERT_FALSE(isWriteEcho(ev.frame));
    TEST_ASSERT_TRUE(p2.next(ev));
    TEST_ASSERT_FALSE(isWriteEcho(ev.frame));
}

void test_measurement_tagged_with_last_command() {
    // Hardware log 2026-12-06: continuous frames after a laser-off command
    // carry func 0x01BE. Two back to back, as they arrive on the wire.
    const uint8_t f[] = {0xAA, 0x00, 0x01, 0xBE, 0x00, 0x04, 0x00, 0x00, 0x06, 0x95, 0x00, 0x63, 0xC1};
    Parser p;
    feedAll(p, f, sizeof(f));
    feedAll(p, f, sizeof(f));
    Parser::Event ev;
    for (int i = 0; i < 2; ++i) {
        TEST_ASSERT_TRUE(p.next(ev));
        TEST_ASSERT_EQUAL(Parser::EventType::FRAME, ev.type);
        Measurement m;
        TEST_ASSERT_TRUE(decodeMeasurement(ev.frame, m));
        TEST_ASSERT_EQUAL_UINT32(695, m.distMm);
        TEST_ASSERT_EQUAL_UINT16(63, m.signal);
        TEST_ASSERT_EQUAL_HEX16(FUNC_LASER, m.func);
    }
    TEST_ASSERT_FALSE(p.next(ev));
}

void test_invalid_bcd_rejected() {
    uint8_t f[13];
    memcpy(f, MEAS, 13);
    f[9] = 0x3A;
    f[12] = checksum(f, 13);
    Parser p;
    feedAll(p, f, 13);
    Parser::Event ev;
    TEST_ASSERT_TRUE(p.next(ev));
    Measurement m;
    TEST_ASSERT_FALSE(decodeMeasurement(ev.frame, m));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_checksum_vendor_example);
    RUN_TEST(test_build_read_matches_vendor_examples);
    RUN_TEST(test_build_write_matches_poc_commands);
    RUN_TEST(test_build_write_rejects_too_long);
    RUN_TEST(test_parse_measurement_frame);
    RUN_TEST(test_parse_register_replies);
    RUN_TEST(test_negative_temperature);
    RUN_TEST(test_junk_before_head);
    RUN_TEST(test_bad_checksum_then_valid_frame);
    RUN_TEST(test_resync_on_head_inside_lost_frame);
    RUN_TEST(test_split_feed_one_byte_at_a_time);
    RUN_TEST(test_flush_reports_truncated);
    RUN_TEST(test_overflow_on_huge_count);
    RUN_TEST(test_continuous_echo_is_ack_not_measurement);
    RUN_TEST(test_measurement_tagged_with_last_command);
    RUN_TEST(test_invalid_bcd_rejected);
    return UNITY_END();
}
