#include "Debounce.h"

void Debouncer::reset(bool rawActive, uint32_t nowMs) {
    raw_ = rawActive;
    stable_ = rawActive;
    pressPending_ = false;
    rawSinceMs_ = nowMs;
}

void Debouncer::update(bool rawActive, uint32_t nowMs) {
    if (rawActive != raw_) {
        raw_ = rawActive;
        rawSinceMs_ = nowMs;
        return;
    }
    // Unsigned subtraction: correct across the millis() wrap-around.
    if (raw_ != stable_ && nowMs - rawSinceMs_ >= stableMs_) {
        stable_ = raw_;
        if (stable_) pressPending_ = true;
    }
}

bool Debouncer::takePress() {
    const bool p = pressPending_;
    pressPending_ = false;
    return p;
}
