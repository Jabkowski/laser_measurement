// Serial console: reads command lines without blocking and runs them.
// A single letter is a laser/test command, a word is a motor command.
// Every output line starts with '#'.
#pragma once

#include "Motor.h"

void consolePoll();  // call on every loop() pass
void printHelp();

// Shared messages.
void printLaserBusy();
void printMotorRefused(Motor::Result r);
