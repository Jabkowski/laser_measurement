// Debouncer for a mechanical switch, sampled by polling.
// Hardware-independent: the caller reads the pin and passes the level and time.
// Unit tests: test/test_debounce (pio test -e native).
#pragma once

#include <stdint.h>

class Debouncer {
public:
    // stableMs: how long the raw level must stay unchanged before it is accepted.
    explicit Debouncer(uint32_t stableMs) : stableMs_(stableMs) {}

    // Sets the state without generating an event (e.g. the level at startup).
    void reset(bool rawActive, uint32_t nowMs);

    // Feed one sample. A change is accepted once the raw level has been the
    // same for stableMs; any change in between restarts the wait.
    void update(bool rawActive, uint32_t nowMs);

    // True once for every accepted inactive -> active edge.
    bool takePress();

    bool active() const { return stable_; }

private:
    uint32_t stableMs_;
    bool raw_ = false;
    bool stable_ = false;
    bool pressPending_ = false;
    uint32_t rawSinceMs_ = 0;
};
