// Unit tests for lib/Debounce. Run on the PC: pio test -e native
#include <unity.h>

#include "Debounce.h"

static constexpr uint32_t STABLE_MS = 20;

void setUp() {}
void tearDown() {}

// Feeds a constant level every 1 ms from t to t + ms (exclusive); returns the end time.
static uint32_t hold(Debouncer& d, bool level, uint32_t t, uint32_t ms) {
    for (uint32_t i = 0; i < ms; ++i) d.update(level, t + i);
    return t + ms;
}

static void test_bouncy_press_gives_one_event() {
    Debouncer d(STABLE_MS);
    d.reset(false, 0);
    uint32_t t = 100;
    for (int i = 0; i < 5; ++i) {  // 5 ms of bounce, 1 ms per level
        d.update(true, t++);
        d.update(false, t++);
    }
    t = hold(d, true, t, STABLE_MS + 1);
    TEST_ASSERT_TRUE(d.active());
    TEST_ASSERT_TRUE(d.takePress());
    TEST_ASSERT_FALSE(d.takePress());
}

static void test_holding_does_not_repeat() {
    Debouncer d(STABLE_MS);
    d.reset(false, 0);
    uint32_t t = hold(d, true, 0, STABLE_MS + 1);
    TEST_ASSERT_TRUE(d.takePress());
    hold(d, true, t, 5000);
    TEST_ASSERT_FALSE(d.takePress());
    TEST_ASSERT_TRUE(d.active());
}

static void test_short_glitch_ignored() {
    Debouncer d(STABLE_MS);
    d.reset(false, 0);
    uint32_t t = hold(d, true, 0, STABLE_MS - 1);
    hold(d, false, t, 100);
    TEST_ASSERT_FALSE(d.takePress());
    TEST_ASSERT_FALSE(d.active());
}

static void test_release_then_second_press() {
    Debouncer d(STABLE_MS);
    d.reset(false, 0);
    uint32_t t = hold(d, true, 0, STABLE_MS + 1);
    TEST_ASSERT_TRUE(d.takePress());
    t = hold(d, false, t, STABLE_MS + 1);
    TEST_ASSERT_FALSE(d.active());
    TEST_ASSERT_FALSE(d.takePress());  // release is not a press
    hold(d, true, t, STABLE_MS + 1);
    TEST_ASSERT_TRUE(d.takePress());
}

static void test_pressed_at_reset_is_not_an_event() {
    Debouncer d(STABLE_MS);
    d.reset(true, 0);
    hold(d, true, 0, 100);
    TEST_ASSERT_TRUE(d.active());
    TEST_ASSERT_FALSE(d.takePress());
}

static void test_millis_wraparound() {
    Debouncer d(STABLE_MS);
    const uint32_t t0 = UINT32_MAX - 5;
    d.reset(false, t0);
    hold(d, true, t0, STABLE_MS + 1);  // crosses 0xFFFFFFFF -> 0
    TEST_ASSERT_TRUE(d.takePress());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_bouncy_press_gives_one_event);
    RUN_TEST(test_holding_does_not_repeat);
    RUN_TEST(test_short_glitch_ignored);
    RUN_TEST(test_release_then_second_press);
    RUN_TEST(test_pressed_at_reset_is_not_an_event);
    RUN_TEST(test_millis_wraparound);
    return UNITY_END();
}
