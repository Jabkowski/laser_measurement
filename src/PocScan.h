// PoC continuous scan (roadmap phase 4, variant A): the laser runs in
// continuous mode and the motor moves one microstep per laser frame.
// Kept only to compare against the stop-and-measure scan; not the target design.
#pragma once

namespace pocscan {

void start();         // command C: laser continuous + energize the motor
void stop();          // command X: stop the laser, return the motor to the start position
void onLaserFrame();  // call for every measurement frame
void cancel();        // forget the motor part (after de, stop or a motor error)
bool active();        // the motor part is running

}  // namespace pocscan
