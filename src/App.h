// Device objects shared by the firmware modules. Defined in main.cpp.
#pragma once

#include <ESP32Encoder.h>

#include "HomeSwitch.h"
#include "LaserM01.h"
#include "Motor.h"

extern LaserM01 laser;
extern ESP32Encoder encoder;
extern Motor motor;
extern HomeSwitch homeSwitch;

inline long encCount() { return static_cast<long>(encoder.getCount()); }

// Longest loop() period since the last call, in microseconds; resets it (command 'M').
uint32_t takeLoopMaxUs();
