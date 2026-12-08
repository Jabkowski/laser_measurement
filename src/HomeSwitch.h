// Home / zero switch on PIN_HOME_SW, active LOW.
// Prototype: manual push button (internal pull-up, no RC filter).
// PCB: D2F-01F home switch (external pull-up, RC filter).
// Call poll() on every loop() pass; takePress() reports each debounced click once.
#pragma once

#include <Arduino.h>

#include "Debounce.h"
#include "hw_config.h"

class HomeSwitch {
public:
    // Design choice, not a measurement constant: mechanical contact bounce
    // lasts a few ms, and 20 ms is still far below the length of a human click.
    static constexpr uint32_t DEBOUNCE_MS = 20;

    void begin();
    void poll(uint32_t nowMs);
    bool takePress() { return deb_.takePress(); }
    bool pressed() const { return deb_.active(); }

private:
    Debouncer deb_{DEBOUNCE_MS};
};
