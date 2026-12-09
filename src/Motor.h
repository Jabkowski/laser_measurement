// Non-blocking stepper control through a Pololu Tic T825 on I2C.
//
// Call poll() on every loop() pass. It rate-limits I2C traffic to one status
// read every POLL_MS and queues events (move done, error) for the caller.
//
// The motor is energized and de-energized only through energize()/deenergize()
// (or by the Tic itself on an error). It keeps holding between moves.
//
// "Move done" means the Tic's current position equals the target, i.e. the
// Tic has finished issuing steps (open loop). Whether the shaft actually got
// there is checked with the encoder (roadmap 1.3 / 1.5).
#pragma once

#include <Arduino.h>
#include <Tic.h>

#include "hw_config.h"

enum class MotorEvent : uint8_t {
    MOVE_DONE,  // the Tic reached the target; see lastMoveMs() / position()
    ERROR,      // Tic error or I2C failure; see lastErrorStatus() / lastI2cError()
};

class Motor {
public:
    enum class State : uint8_t {
        ABSENT,   // Tic did not answer on I2C at startup
        OFF,      // de-energized
        HOLDING,  // energized, not moving
        MOVING,   // energized, target not reached yet
        ERROR,    // Tic error, I2C error, or Tic settings mismatch (step mode, command
                  // timeout); use deenergize() to recover from the first two
    };

    enum class Result : uint8_t {
        OK,
        BUSY,            // a move is in progress
        OUT_OF_LIMITS,   // target outside [MOTOR_LIMIT_MIN, MOTOR_LIMIT_MAX]
        NOT_ENERGIZED,   // the command needs the motor energized (state HOLDING)
        NO_TIC,          // Tic not found at startup
        TIC_ERROR,       // the motor is in ERROR, or the Tic settings do not match the config
    };

    struct Status {
        int32_t currentPos, targetPos;
        bool energized, positionUncertain;
        uint8_t operationState;     // TicOperationState
        uint16_t errorStatus;       // raw bit field, bit n = TicError n
        uint32_t errorsOccurred;    // latched since the last read (read clears it)
        uint8_t stepMode;           // TicStepMode
        uint32_t maxSpeed;          // microsteps per 10000 s
        uint32_t maxAccel;          // microsteps per 100 s^2
        uint32_t maxDecel;
        uint16_t vinMv;
        uint16_t currentLimitMa;
        uint8_t i2cError;           // pololu/Tic getLastError() after the reads
    };

    explicit Motor(uint8_t address) : tic_(address) {}

    // Initializes I2C, probes the Tic, reports its state and de-energizes it.
    void begin(Print& log);
    void poll(uint32_t nowMs);

    Result energize();
    Result deenergize();
    Result moveTo(int32_t pos);
    Result moveBy(int32_t delta);
    Result stop();                 // halt and hold where it is
    Result setZero();              // set the current position to 0 (not while moving)

    bool takeEvent(MotorEvent& out);
    // Reads a full status snapshot from the Tic (several I2C reads; for user commands).
    bool readStatus(Status& out);
    // Reads only the Tic max speed setting (microsteps per 10000 s), without
    // touching the latched error flags that readStatus() clears.
    bool readMaxSpeed(uint32_t& out);

    State state() const { return state_; }
    int32_t position() const { return pos_; }       // last position read from the Tic
    int32_t target() const { return target_; }
    uint32_t lastMoveMs() const { return moveMs_; } // duration of the last completed move
    uint16_t lastErrorStatus() const { return errStatus_; }
    uint8_t lastI2cError() const { return i2cErr_; }
    bool stepModeOk() const { return stepModeOk_; }
    uint16_t cmdTimeoutMs() const { return cmdTimeoutMs_; }  // Tic setting read at startup; must be 0
    bool configOk() const { return stepModeOk_ && cmdTimeoutMs_ == 0; }

    static const char* stateName(State s);
    static const char* resultText(Result r);
    static bool withinLimits(int32_t pos) { return pos >= MOTOR_LIMIT_MIN && pos <= MOTOR_LIMIT_MAX; }

    // Status read period. A loop-load choice (I2C traffic vs. reaction time),
    // not a measurement constant.
    static constexpr uint32_t POLL_MS = 10;

private:
    Result checkReady() const;
    void enterError();
    void pushEvent(MotorEvent e);

    TicI2C tic_;
    State state_ = State::ABSENT;
    bool stepModeOk_ = false;
    uint16_t cmdTimeoutMs_ = 0;
    int32_t pos_ = 0;
    int32_t target_ = 0;
    uint32_t nowMs_ = 0;
    uint32_t lastPollMs_ = 0;
    uint32_t moveStartMs_ = 0;
    uint32_t moveMs_ = 0;
    uint16_t errStatus_ = 0;
    uint8_t i2cErr_ = 0;

    static constexpr size_t EVENT_QUEUE = 4;
    MotorEvent events_[EVENT_QUEUE] = {};
    size_t evHead_ = 0, evCount_ = 0;
};
