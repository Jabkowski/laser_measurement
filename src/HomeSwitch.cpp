#include "HomeSwitch.h"

#if HAS_HOME_SW

static bool readActive() { return digitalRead(PIN_HOME_SW) == LOW; }  // active LOW

void HomeSwitch::begin() {
    pinMode(PIN_HOME_SW, HOME_SW_INTERNAL_PULLUP ? INPUT_PULLUP : INPUT);
    deb_.reset(readActive(), millis());
}

void HomeSwitch::poll(uint32_t nowMs) { deb_.update(readActive(), nowMs); }

#else  // no switch on this board: never pressed

void HomeSwitch::begin() {}
void HomeSwitch::poll(uint32_t) {}

#endif
