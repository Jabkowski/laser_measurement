#include "Motor.h"

#include <Wire.h>

namespace {

constexpr uint16_t errBit(TicError e) { return static_cast<uint16_t>(1u << static_cast<uint8_t>(e)); }

// Error status bits that are part of normal operation, not faults:
// - IntentionallyDeenergized is set whenever the motor is off (always ignored).
// - SafeStartViolation is set until exitSafeStart() (ignored only while OFF).
constexpr uint16_t ERR_ALWAYS_OK = errBit(TicError::IntentionallyDeenergized);
constexpr uint16_t ERR_OK_WHEN_OFF = ERR_ALWAYS_OK | errBit(TicError::SafeStartViolation);

// The step mode the Tic must report for the TIC_MICROSTEPS value in hw_config.h.
constexpr TicStepMode expectedStepMode() {
    return TIC_MICROSTEPS == 1   ? TicStepMode::Microstep1
         : TIC_MICROSTEPS == 2   ? TicStepMode::Microstep2
         : TIC_MICROSTEPS == 4   ? TicStepMode::Microstep4
         : TIC_MICROSTEPS == 8   ? TicStepMode::Microstep8
         : TIC_MICROSTEPS == 16  ? TicStepMode::Microstep16
         : TIC_MICROSTEPS == 32  ? TicStepMode::Microstep32
         : TIC_MICROSTEPS == 64  ? TicStepMode::Microstep64
         : TIC_MICROSTEPS == 128 ? TicStepMode::Microstep128
                                 : TicStepMode::Microstep256;
}
static_assert(TIC_MICROSTEPS == 1 || TIC_MICROSTEPS == 2 || TIC_MICROSTEPS == 4 || TIC_MICROSTEPS == 8 ||
                  TIC_MICROSTEPS == 16 || TIC_MICROSTEPS == 32 || TIC_MICROSTEPS == 64 ||
                  TIC_MICROSTEPS == 128 || TIC_MICROSTEPS == 256,
              "TIC_MICROSTEPS must be a step mode the Tic supports");
// Tic settings (EEPROM) layout, from the "Settings reference" section of the
// Tic user's guide: command timeout, uint16 little-endian, in ms, 0 = disabled.
constexpr uint8_t TIC_SETTING_COMMAND_TIMEOUT = 0x09;

static_assert(MOTOR_LIMIT_MIN < 0 && MOTOR_LIMIT_MAX > 0, "position 0 must lie inside the soft limits");

}  // namespace

void Motor::begin(Print& log) {
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    Wire.setClock(I2C_CLOCK_HZ);

    Wire.beginTransmission(TIC_I2C_ADDR);
    if (Wire.endTransmission() != 0) {
        state_ = State::ABSENT;
        log.printf("# motor: no Tic at I2C 0x%02X, motor commands disabled\n", TIC_I2C_ADDR);
        return;
    }
    tic_.setProduct(TicProduct::T825);  // needed for the current limit units

    // The ESP32 can reset while the Tic stays powered (upload, EN button). The
    // Tic then keeps its position counter and may still be energized.
    pos_ = tic_.getCurrentPosition();
    target_ = pos_;
    const bool wasEnergized = tic_.getEnergized();
    const bool uncertain = tic_.getPositionUncertain();
    const auto stepMode = tic_.getStepMode();
    log.printf("# motor: Tic found, position=%ld energized=%d position_uncertain=%d step_mode=%u\n",
               static_cast<long>(pos_), wasEnergized ? 1 : 0, uncertain ? 1 : 0,
               static_cast<unsigned>(stepMode));
    if (pos_ != 0) {
        log.printf("# motor: WARNING Tic position kept from previous session: %ld (use 'zero' if the cable is neutral)\n",
                   static_cast<long>(pos_));
    }

    tic_.deenergize();  // documented start state: OFF
    // The CommandTimeout error bit can be latched from Tic startup, and only a
    // "Reset command timeout" command clears it (the timeout itself is disabled
    // in the Tic settings, so no keep-alive is needed after this).
    tic_.resetCommandTimeout();
    state_ = State::OFF;

    stepModeOk_ = (stepMode == expectedStepMode());
    if (!stepModeOk_) {
        log.printf("# motor: ERROR Tic step mode %u, config expects %u (1/%ld): moves refused\n",
                   static_cast<unsigned>(stepMode), static_cast<unsigned>(expectedStepMode()),
                   static_cast<long>(TIC_MICROSTEPS));
        state_ = State::ERROR;
    }

    // The firmware sends no keep-alive, so the Tic command timeout must be
    // disabled in the Tic settings (roadmap 1.2 decision). If it is enabled,
    // the Tic de-energizes the motor a moment after every command.
    uint8_t buf[2] = {0, 0};
    tic_.getSetting(TIC_SETTING_COMMAND_TIMEOUT, sizeof(buf), buf);
    cmdTimeoutMs_ = static_cast<uint16_t>(buf[0] | (buf[1] << 8));
    if (tic_.getLastError() == 0 && cmdTimeoutMs_ != 0) {
        log.printf("# motor: ERROR Tic command timeout is enabled (%u ms): moves refused. "
                   "Disable it in Tic Control Center and apply settings\n",
                   static_cast<unsigned>(cmdTimeoutMs_));
        state_ = State::ERROR;
    }

    if (tic_.getLastError() != 0) {
        i2cErr_ = tic_.getLastError();
        log.printf("# motor: ERROR I2C error %u during startup\n", i2cErr_);
        state_ = State::ERROR;
    }
}

void Motor::poll(uint32_t nowMs) {
    nowMs_ = nowMs;
    if (state_ == State::ABSENT) return;
    if (nowMs - lastPollMs_ < POLL_MS) return;
    lastPollMs_ = nowMs;

    const uint16_t err = tic_.getErrorStatus();
    if (tic_.getLastError() != 0) {
        i2cErr_ = tic_.getLastError();
        enterError();
        return;
    }
    errStatus_ = err;
    if (state_ == State::ERROR) return;  // already reported; wait for deenergize()

    const uint16_t okMask = (state_ == State::OFF) ? ERR_OK_WHEN_OFF : ERR_ALWAYS_OK;
    if ((err & ~okMask) != 0) {
        enterError();
        return;
    }

    if (state_ == State::MOVING) {
        const int32_t p = tic_.getCurrentPosition();
        if (tic_.getLastError() != 0) {
            i2cErr_ = tic_.getLastError();
            enterError();
            return;
        }
        pos_ = p;
        if (pos_ == target_) {
            moveMs_ = nowMs - moveStartMs_;
            state_ = State::HOLDING;
            pushEvent(MotorEvent::MOVE_DONE);
        }
    }
}

void Motor::enterError() {
    if (state_ == State::ERROR) return;
    // A move in progress is not reported as done. The Tic decides what the
    // motor does (it usually de-energizes on an error).
    const int32_t p = tic_.getCurrentPosition();
    if (tic_.getLastError() == 0) pos_ = p;
    state_ = State::ERROR;
    pushEvent(MotorEvent::ERROR);
}

Motor::Result Motor::checkReady() const {
    switch (state_) {
        case State::ABSENT:  return Result::NO_TIC;
        case State::ERROR:   return Result::TIC_ERROR;
        case State::OFF:     return Result::NOT_ENERGIZED;
        case State::MOVING:  return Result::BUSY;
        case State::HOLDING: return Result::OK;
    }
    return Result::TIC_ERROR;
}

Motor::Result Motor::energize() {
    if (state_ == State::ABSENT) return Result::NO_TIC;
    if (state_ == State::ERROR || !configOk()) return Result::TIC_ERROR;
    if (state_ != State::OFF) return Result::OK;  // already energized
    tic_.exitSafeStart();
    tic_.energize();
    pos_ = tic_.getCurrentPosition();
    target_ = pos_;
    tic_.setTargetPosition(pos_);  // hold here, whatever target the Tic had before
    if (tic_.getLastError() != 0) {
        i2cErr_ = tic_.getLastError();
        enterError();
        return Result::TIC_ERROR;
    }
    state_ = State::HOLDING;
    return Result::OK;
}

Motor::Result Motor::deenergize() {
    if (state_ == State::ABSENT) return Result::NO_TIC;
    tic_.deenergize();
    tic_.resetCommandTimeout();  // see begin()
    const int32_t p = tic_.getCurrentPosition();
    if (tic_.getLastError() != 0) {
        i2cErr_ = tic_.getLastError();
        state_ = State::ERROR;
        return Result::TIC_ERROR;
    }
    pos_ = p;
    target_ = p;
    i2cErr_ = 0;
    // A Tic settings mismatch is a configuration error: it stays until fixed.
    state_ = configOk() ? State::OFF : State::ERROR;
    return Result::OK;
}

Motor::Result Motor::moveTo(int32_t pos) {
    const Result r = checkReady();
    if (r != Result::OK) return r;
    if (!withinLimits(pos)) return Result::OUT_OF_LIMITS;
    tic_.setTargetPosition(pos);
    if (tic_.getLastError() != 0) {
        i2cErr_ = tic_.getLastError();
        enterError();
        return Result::TIC_ERROR;
    }
    target_ = pos;
    moveStartMs_ = millis();
    state_ = State::MOVING;
    lastPollMs_ = moveStartMs_ - POLL_MS;  // check on the next poll
    return Result::OK;
}

Motor::Result Motor::moveBy(int32_t delta) {
    const Result r = checkReady();
    if (r != Result::OK) return r;
    // 64-bit sum: a large delta must not wrap around into the limits.
    const int64_t pos = static_cast<int64_t>(pos_) + delta;
    if (pos < MOTOR_LIMIT_MIN || pos > MOTOR_LIMIT_MAX) return Result::OUT_OF_LIMITS;
    return moveTo(static_cast<int32_t>(pos));
}

Motor::Result Motor::stop() {
    if (state_ == State::ABSENT) return Result::NO_TIC;
    if (state_ == State::ERROR) return Result::TIC_ERROR;
    if (state_ == State::OFF) return Result::NOT_ENERGIZED;
    tic_.haltAndHold();
    const int32_t p = tic_.getCurrentPosition();
    if (tic_.getLastError() != 0) {
        i2cErr_ = tic_.getLastError();
        enterError();
        return Result::TIC_ERROR;
    }
    pos_ = p;
    target_ = p;
    state_ = State::HOLDING;
    return Result::OK;
}

Motor::Result Motor::setZero() {
    if (state_ == State::ABSENT) return Result::NO_TIC;
    if (state_ == State::ERROR) return Result::TIC_ERROR;
    if (state_ == State::MOVING) return Result::BUSY;
    tic_.haltAndSetPosition(0);
    if (tic_.getLastError() != 0) {
        i2cErr_ = tic_.getLastError();
        enterError();
        return Result::TIC_ERROR;
    }
    pos_ = 0;
    target_ = 0;
    return Result::OK;
}

bool Motor::readStatus(Status& s) {
    if (state_ == State::ABSENT) return false;
    s.currentPos = tic_.getCurrentPosition();
    s.targetPos = tic_.getTargetPosition();
    s.energized = tic_.getEnergized();
    s.positionUncertain = tic_.getPositionUncertain();
    s.operationState = static_cast<uint8_t>(tic_.getOperationState());
    s.errorStatus = tic_.getErrorStatus();
    s.errorsOccurred = tic_.getErrorsOccurred();
    s.stepMode = static_cast<uint8_t>(tic_.getStepMode());
    s.maxSpeed = tic_.getMaxSpeed();
    s.maxAccel = tic_.getMaxAccel();
    s.maxDecel = tic_.getMaxDecel();
    s.vinMv = tic_.getVinVoltage();
    s.currentLimitMa = tic_.getCurrentLimit();
    s.i2cError = tic_.getLastError();
    return true;
}

bool Motor::readMaxSpeed(uint32_t& out) {
    if (state_ == State::ABSENT) return false;
    out = tic_.getMaxSpeed();
    return tic_.getLastError() == 0;
}

void Motor::pushEvent(MotorEvent e) {
    if (evCount_ == EVENT_QUEUE) return;  // caller is not draining; drop newest
    events_[(evHead_ + evCount_) % EVENT_QUEUE] = e;
    evCount_++;
}

bool Motor::takeEvent(MotorEvent& out) {
    if (evCount_ == 0) return false;
    out = events_[evHead_];
    evHead_ = (evHead_ + 1) % EVENT_QUEUE;
    evCount_--;
    return true;
}

const char* Motor::stateName(State s) {
    switch (s) {
        case State::ABSENT:  return "ABSENT";
        case State::OFF:     return "OFF";
        case State::HOLDING: return "HOLDING";
        case State::MOVING:  return "MOVING";
        case State::ERROR:   return "ERROR";
    }
    return "?";
}

const char* Motor::resultText(Result r) {
    switch (r) {
        case Result::OK:            return "ok";
        case Result::BUSY:          return "busy, a move is in progress";
        case Result::OUT_OF_LIMITS: return "out of limits";
        case Result::NOT_ENERGIZED: return "not energized (use 'en')";
        case Result::NO_TIC:        return "no Tic on I2C";
        case Result::TIC_ERROR:     return "motor in ERROR (see 'ms', recover with 'de')";
    }
    return "?";
}
