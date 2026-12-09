// Unit tests for lib/SampleFormat. Run on the PC: pio test -e native
#include <string.h>
#include <unity.h>

#include "SampleFormat.h"

using namespace sample;

void setUp() {}
void tearDown() {}

static Sample makeSample() {
    Sample s{};
    s.seq = 12;
    s.tReqMs = 1000;
    s.tRxMs = 1352;
    s.encBefore = 2500;
    s.encAfter = 2501;
    s.ticPos = 1000;
    s.distMm = 1234;
    s.quality = 87;
    return s;
}

static void test_sample_field_order() {
    char buf[96];
    const size_t len = formatSample(buf, sizeof buf, makeSample());
    TEST_ASSERT_EQUAL_STRING("S,12,1000,1352,2500,2501,1000,1234,87", buf);
    TEST_ASSERT_EQUAL(strlen(buf), len);
}

static void test_sample_negative_counts_and_invalid_quality() {
    Sample s = makeSample();
    s.encBefore = -3400;
    s.encAfter = -3401;
    s.ticPos = -850;
    s.quality = QUALITY_INVALID;
    char buf[96];
    formatSample(buf, sizeof buf, s);
    TEST_ASSERT_EQUAL_STRING("S,12,1000,1352,-3400,-3401,-850,1234,-1", buf);
}

static void test_sample_extreme_values_fit() {
    Sample s{};
    s.seq = s.tReqMs = s.tRxMs = s.distMm = UINT32_MAX;
    s.encBefore = s.encAfter = s.ticPos = s.quality = INT32_MIN;
    char buf[96];
    TEST_ASSERT_TRUE(formatSample(buf, sizeof buf, s) > 0);
    TEST_ASSERT_EQUAL_STRING(
        "S,4294967295,4294967295,4294967295,-2147483648,-2147483648,-2147483648,4294967295,-2147483648", buf);
}

static void test_sample_truncation_returns_zero() {
    char buf[10];
    TEST_ASSERT_EQUAL(0, formatSample(buf, sizeof buf, makeSample()));
    TEST_ASSERT_EQUAL_STRING("", buf);
}

static void test_header_all_params() {
    const Header h{"abc123-dirty", "stop", 8, 200, 3};
    char buf[128];
    formatHeader(buf, sizeof buf, h);
    TEST_ASSERT_EQUAL_STRING("#H,fw=abc123-dirty,mode=stop,step=8,settle_ms=200,repeats=3", buf);
}

static void test_header_unused_params_are_dash() {
    const Header h{"v1", "single", -1, -1, -1};
    char buf[128];
    formatHeader(buf, sizeof buf, h);
    TEST_ASSERT_EQUAL_STRING("#H,fw=v1,mode=single,step=-,settle_ms=-,repeats=-", buf);
}

static void test_header_null_strings() {
    const Header h{nullptr, nullptr, 0, -1, 1};
    char buf[128];
    formatHeader(buf, sizeof buf, h);
    TEST_ASSERT_EQUAL_STRING("#H,fw=unknown,mode=-,step=0,settle_ms=-,repeats=1", buf);
}

static void test_columns_match_sample_fields() {
    // Same number of comma-separated fields in #C and S lines.
    char buf[96];
    formatSample(buf, sizeof buf, makeSample());
    auto commas = [](const char* p) {
        int c = 0;
        for (; *p; ++p) c += (*p == ',');
        return c;
    };
    TEST_ASSERT_EQUAL(commas(COLUMNS_LINE), commas(buf));
    TEST_ASSERT_EQUAL('#', COLUMNS_LINE[0]);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_sample_field_order);
    RUN_TEST(test_sample_negative_counts_and_invalid_quality);
    RUN_TEST(test_sample_extreme_values_fit);
    RUN_TEST(test_sample_truncation_returns_zero);
    RUN_TEST(test_header_all_params);
    RUN_TEST(test_header_unused_params_are_dash);
    RUN_TEST(test_header_null_strings);
    RUN_TEST(test_columns_match_sample_fields);
    return UNITY_END();
}
