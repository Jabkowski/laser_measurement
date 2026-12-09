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

// Prints the #H scan header (scan parameters, '-' for a negative = unused
// value) and the #C column line. Parsers use these to interpret the S lines.
void printHeader(const char* mode, int32_t stepUsteps, int32_t settleMs, int32_t repeats);
// Prints the header only if the last one printed was for a different mode.
void ensureHeader(const char* mode);

// Encoder filter vs. the Tic max_speed setting; prints a warning if the motor
// can turn faster than the filter allows (see hw_config.h). Returns true if OK.
bool checkEncoderFilter(uint32_t ticMaxSpeed, bool printOk);  // Tic units: ustep per 10000 s

// Shared messages.
void printLaserBusy();
void printMotorRefused(Motor::Result r);
