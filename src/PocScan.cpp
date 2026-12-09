#include "PocScan.h"

#include "App.h"
#include "Console.h"

namespace pocscan {
namespace {
bool active_ = false;       // the motor part of the scan is running
int32_t startPos_ = 0;      // position to return to on stop()
bool limitWarned_ = false;  // "out of limits" printed once per run
}  // namespace

bool active() { return active_; }
void cancel() { active_ = false; }

void start() {
    if (!laser.startContinuous()) {
        printLaserBusy();
        return;
    }
    printHeader("poc_cont", 1, -1, -1);  // one microstep per frame, no settle, no repeats
    Serial.println("# continuous mode started");
    const Motor::Result r = motor.energize();
    if (r != Motor::Result::OK) {
        printMotorRefused(r);
        Serial.println("# continuous mode without motor");
        return;
    }
    active_ = true;
    startPos_ = motor.position();
    limitWarned_ = false;
}

// Ends a continuous scan: laser and motor together. The motor stays energized.
void stop() {
    const bool laserWasCont = laser.isContinuous();
    if (!laserWasCont && !active_) {
        Serial.println("# not in continuous mode");
        return;
    }
    if (active_) {
        active_ = false;
        motor.stop();  // a 1-ustep move may be in progress
        const Motor::Result r = motor.moveTo(startPos_);
        if (r == Motor::Result::OK) {
            Serial.printf("# motor returning to start position %ld\n", static_cast<long>(startPos_));
        } else {
            printMotorRefused(r);
        }
    }
    if (laserWasCont) {
        laser.stopContinuous();
        Serial.printf("# continuous stop sent (%s), watching for frames for %lu ms\n",
                      LaserM01::stopMethodName(laser.stopMethod()),
                      static_cast<unsigned long>(LaserM01::CONT_STALL_MS));
    }
}

void onLaserFrame() {
    if (!active_ || !laser.isContinuous() || motor.state() != Motor::State::HOLDING) return;
    const Motor::Result r = motor.moveBy(1);
    if (r == Motor::Result::OUT_OF_LIMITS && !limitWarned_) {
        printMotorRefused(r);
        limitWarned_ = true;
    }
}

}  // namespace pocscan
