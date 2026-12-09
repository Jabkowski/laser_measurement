// Non-blocking driver for the M01 laser rangefinder on a HardwareSerial port.
//
// Call poll() on every loop() pass. It never blocks: it drains the UART RX
// FIFO into the protocol parser (lib/M01Protocol), tracks the one outstanding
// request and its timeout, and queues measurements and events for the caller.
//
// Timing note: t_rx_ms is the millis() of the poll() pass that saw the last
// byte of a frame, so its resolution is the loop() period.
//
// Stamps (roadmap 1.3): an optional stamp source (the encoder count) is read at
// the two edges of every measurement window, inside the driver:
//   before: right before a measurement command is written to the UART, or, in
//           continuous mode, when the previous result frame completed (frames
//           there have no request of their own);
//   after:  when the result frame completes, before anything else is done.
#pragma once

#include <Arduino.h>

#include "M01Protocol.h"
#include "hw_config.h"

struct LaserMeasurement {
    uint32_t seq;      // increments for every decoded measurement since boot
    uint32_t tReqMs;   // millis() at the start of the measurement window (see stamps above)
    uint32_t tRxMs;    // millis() when the frame was completed
    int32_t stampBefore;  // stamp source at tReqMs (0 without a stamp source)
    int32_t stampAfter;   // stamp source at tRxMs
    uint32_t distMm;
    uint16_t signal;   // bytes 10-11, BCD-decoded signal strength; m01::SIGNAL_INVALID if not BCD
    uint16_t func;     // code of the last command the module received (not the frame type)
};

enum class LaserEvent : uint8_t {
    TIMEOUT,        // a request got no reply in time (see lastTimeoutFunc())
    CONT_STALLED,   // continuous mode: no frame for CONT_STALL_MS
    CONT_RESTARTED, // auto-restart re-sent the continuous command
    BAD_FRAME,      // checksum error / overflow / truncated frame / junk bytes
    REPLY,          // a register reply arrived (temp, voltage, status, version)
    ACK,            // the module echoed a write command (see lastAckFunc())
    RESET_DONE,     // power-cycle finished
    STOP_REPORT,    // the stop observation window ended (see stopFrames())
    UNSOLICITED,    // a result frame arrived while nothing was requested
};

// How stopContinuous() tries to end continuous mode. The vendor docs say
// nothing about it. Laser-off was tested on 2026-12-06 and does NOT stop it.
enum class StopMethod : uint8_t {
    STOP_BYTE,    // a single 0x58 ('X') byte: the convention of similar modules, unverified
    SINGLE_SHOT,  // a single-measurement command (write 0x0020), replacing the mode
    STATUS_READ,  // any other command: read 0x0000
    LASER_OFF,    // write 0x01BE = 0: tested, does not stop continuous mode
    COUNT
};

class LaserM01 {
public:
    using StampFn = int32_t (*)();

    enum class State : uint8_t { IDLE, WAIT_REPLY, CONTINUOUS, STOPPING, RESET_LOW, RESET_BOOT };

    void begin(HardwareSerial& uart, Print& log);
    void poll(uint32_t nowMs);

    // Requests. Each returns false if the driver is busy (not IDLE).
    bool requestSingle();          // write 0x0020: single measurement (vendor docs)
    bool requestSingleLegacy();    // write 0x0022 with data 0: what the PoC sent as "quick"
    bool startContinuous();        // write 0x0021
    bool setLaser(bool on);        // write 0x01BE
    bool requestStatus();          // read 0x0000
    bool requestTemperature();     // read 0x0007
    bool requestVoltage();         // read 0x0006
    bool requestVersion(uint16_t func);  // read 0x000A / 0x000C / 0x000E

    // Leaves continuous mode with the selected StopMethod, then watches the
    // line for CONT_STALL_MS and counts the result frames that still arrive
    // (STOP_REPORT event). Requests are refused until the window ends.
    bool stopContinuous();
    void setStopMethod(StopMethod m) { stopMethod_ = m; }
    StopMethod stopMethod() const { return stopMethod_; }
    static const char* stopMethodName(StopMethod m);
    uint32_t stopFrames() const { return stopFrames_; }           // frames seen in the window
    uint32_t stopLastFrameDelayMs() const { return stopLastDelayMs_; }  // last one, ms after stop

    // Power-cycles the module through ENA (prototype only). Always accepted.
    bool reset();

    // Function read at the edges of each measurement window (the encoder count).
    void setStampSource(StampFn f) { stampFn_ = f; }

    void setAutoRestartContinuous(bool on) { autoRestart_ = on; }
    void setHexDump(bool on) { hexDump_ = on; }
    bool hexDump() const { return hexDump_; }

    bool takeMeasurement(LaserMeasurement& out);
    bool takeEvent(LaserEvent& out);

    State state() const { return state_; }
    bool isContinuous() const { return state_ == State::CONTINUOUS; }
    uint16_t lastTimeoutFunc() const { return timeoutFunc_; }
    uint16_t lastReplyFunc() const { return replyFunc_; }  // func of the last REPLY event
    uint16_t lastAckFunc() const { return ackFunc_; }      // func of the last ACK event
    uint16_t lastAckData() const { return ackData_; }      // data word of the last ACK event
    // Why a request was refused, for the user. Empty string when IDLE.
    const char* busyReason() const;
    const m01::Parser::Stats& parserStats() const { return parser_.stats(); }

    // Last register replies; the *Ms fields are 0 until a reply arrives.
    int16_t  lastTempDeciC = 0;   uint32_t lastTempMs = 0;
    uint16_t lastVoltageMv = 0;   uint32_t lastVoltageMs = 0;
    uint16_t lastStatus = 0;      uint32_t lastStatusMs = 0;
    uint16_t lastFunc = 0;        uint16_t lastWord = 0;   // last other 2-byte reply

    // Timing constants.
    // Single measurement: datasheet max measurement time (4 s) + the time to
    // transmit a 13-byte result frame at LASER_BAUD (10 bits per byte, 8N1).
    static constexpr uint32_t MEAS_MAX_MS = 4000;
    static constexpr uint32_t SINGLE_TIMEOUT_MS =
        MEAS_MAX_MS + (m01::MEAS_FRAME_LEN * 10 * 1000 + LASER_BAUD - 1) / LASER_BAUD;
    // Register reads: not in the datasheet. To be confirmed with the hex dump.
    static constexpr uint32_t REG_TIMEOUT_MS = 200;
    // Continuous mode is considered stopped after the datasheet max measurement time.
    static constexpr uint32_t CONT_STALL_MS = MEAS_MAX_MS;
    // A gap of 20 byte-times inside a frame means the frame is broken.
    static constexpr uint32_t BYTE_GAP_MS = (20 * 10 * 1000 + LASER_BAUD - 1) / LASER_BAUD;
    // ENA power-cycle: PoC values, not from the datasheet.
    static constexpr uint32_t RESET_LOW_MS  = 120;
    static constexpr uint32_t RESET_BOOT_MS = 400;

private:
    void send(const uint8_t* frame, size_t len);
    bool sendRead(uint16_t func, uint32_t timeoutMs);
    bool sendWrite(uint16_t func, uint16_t value, uint32_t timeoutMs);
    void expect(uint16_t func, uint32_t timeoutMs);
    void handleFrame(const m01::Frame& f);
    void dump(const char* tag, uint32_t tMs, const uint8_t* bytes, size_t len);
    void pushEvent(LaserEvent e);
    int32_t stamp() const { return stampFn_ ? stampFn_() : 0; }
    void markWindowStart(uint32_t tMs) {
        winStartStamp_ = stamp();
        winStartMs_ = tMs;
    }

    HardwareSerial* uart_ = nullptr;
    Print* log_ = nullptr;
    m01::Parser parser_;

    State state_ = State::IDLE;
    uint16_t expectFunc_ = 0;
    uint32_t deadlineMs_ = 0;
    uint32_t stateSinceMs_ = 0;
    uint32_t lastByteMs_ = 0;
    uint32_t lastContFrameMs_ = 0;
    uint32_t nowMs_ = 0;
    uint16_t timeoutFunc_ = 0;
    uint16_t replyFunc_ = 0;
    uint16_t ackFunc_ = 0;
    uint16_t ackData_ = 0;
    StopMethod stopMethod_ = StopMethod::STOP_BYTE;
    uint32_t stopSentMs_ = 0;
    uint32_t stopFrames_ = 0;
    uint32_t stopLastDelayMs_ = 0;
    bool autoRestart_ = false;
    bool hexDump_ = false;
    uint32_t seq_ = 0;
    StampFn stampFn_ = nullptr;
    int32_t winStartStamp_ = 0;   // stamp at the start of the current measurement window
    uint32_t winStartMs_ = 0;

    static constexpr size_t MEAS_QUEUE = 8;
    LaserMeasurement meas_[MEAS_QUEUE] = {};
    size_t measHead_ = 0, measCount_ = 0;

    static constexpr size_t EVENT_QUEUE = 8;
    LaserEvent events_[EVENT_QUEUE] = {};
    size_t evHead_ = 0, evCount_ = 0;
};
