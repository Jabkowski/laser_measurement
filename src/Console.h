// Serial console: reads command lines without blocking and runs them.
// A single letter is a laser/test command, a word is a motor command.
// Every output line starts with '#'.
#pragma once

#include "Motor.h"

void consolePoll();  // call on every loop() pass
void printHelp();

// Sets the angle reference: encoder count and Tic position both become 0.
// Used by the zero button and the 'zero' command. Refused while the motor moves.
void zeroReference(const char* source);

// Shared messages.
void printLaserBusy();
void printMotorRefused(Motor::Result r);
