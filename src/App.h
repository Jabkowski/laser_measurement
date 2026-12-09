// Device objects shared by the firmware modules. Defined in main.cpp.
#pragma once

#include <ESP32Encoder.h>
#include <soc/soc.h>  // APB_CLK_FREQ: the PCNT filter counts APB clock cycles

#include "HomeSwitch.h"
#include "LaserM01.h"
#include "Motor.h"

extern LaserM01 laser;
extern ESP32Encoder encoder;
extern Motor motor;
extern HomeSwitch homeSwitch;

inline long encCount() { return static_cast<long>(encoder.getCount()); }

#ifndef FW_VERSION
#define FW_VERSION "unknown"  // normally set by tools/pio_git_version.py
#endif

// Encoder glitch filter length in ns (ENC_FILTER_APB_CYCLES, hw_config.h).
inline uint32_t encFilterNs() {
    return static_cast<uint32_t>(uint64_t(ENC_FILTER_APB_CYCLES) * 1000000000ULL / APB_CLK_FREQ);
}

// Highest shaft speed, in microsteps/s, at which the filter still passes the
// shortest legitimate encoder state (derivation in hw_config.h):
//   rev/s = (ENC_MIN_STATE_DEG_E / 360) / (ENC_CPR * t_filter)
inline uint32_t encMaxUstepsPerSec() {
    return static_cast<uint32_t>(uint64_t(ENC_MIN_STATE_DEG_E) * APB_CLK_FREQ * MOTOR_USTEPS_PER_REV /
                                 (360ULL * ENC_CPR * ENC_FILTER_APB_CYCLES));
}

// Longest loop() period since the last call, in microseconds; resets it (command 'M').
uint32_t takeLoopMaxUs();
