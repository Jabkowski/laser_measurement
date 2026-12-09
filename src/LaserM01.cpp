#include "LaserM01.h"

using namespace m01;

// Signed difference, safe across millis() wrap-around.
static inline bool reached(uint32_t now, uint32_t deadline) {
    return static_cast<int32_t>(now - deadline) >= 0;
}

void LaserM01::begin(HardwareSerial& uart, Print& log) {
    uart_ = &uart;
    log_ = &log;
#if HAS_LASER_ENA
    pinMode(PIN_LASER_ENA, OUTPUT);
    digitalWrite(PIN_LASER_ENA, HIGH);
#endif
    uart_->begin(LASER_BAUD, SERIAL_8N1, PIN_LASER_RX, PIN_LASER_TX);
    state_ = State::IDLE;
}

// ------------------------------------------------------------------ poll

void LaserM01::poll(uint32_t nowMs) {
    nowMs_ = nowMs;

    while (uart_->available() > 0) {
        const uint8_t b = static_cast<uint8_t>(uart_->read());
        lastByteMs_ = nowMs;
        parser_.feed(b);
        // Drain after every byte: the parser's event queue is small.
        Parser::Event ev;
        while (parser_.next(ev)) {
            if (ev.type == Parser::EventType::FRAME) {
                dump("RX", nowMs, ev.frame.raw, ev.frame.len);
                handleFrame(ev.frame);
            } else {
                dump("RX!", nowMs, ev.frame.raw, ev.frame.len);
                pushEvent(LaserEvent::BAD_FRAME);
            }
        }
    }

    if (parser_.pending() && nowMs - lastByteMs_ > BYTE_GAP_MS) {
        parser_.flush();
        Parser::Event ev;
        while (parser_.next(ev)) {
            dump("RX!", nowMs, ev.frame.raw, ev.frame.len);
            pushEvent(LaserEvent::BAD_FRAME);
        }
    }

    switch (state_) {
        case State::IDLE:
            break;

        case State::WAIT_REPLY:
            if (reached(nowMs, deadlineMs_)) {
                timeoutFunc_ = expectFunc_;
                state_ = State::IDLE;
                pushEvent(LaserEvent::TIMEOUT);
            }
            break;

        case State::CONTINUOUS:
            if (nowMs - lastContFrameMs_ > CONT_STALL_MS) {
                pushEvent(LaserEvent::CONT_STALLED);
                if (autoRestart_) {
                    uint8_t f[MAX_FRAME];
                    const uint16_t zero = 0;
                    markWindowStart(nowMs);
                    send(f, buildWrite(LASER_ADDR, FUNC_MEAS_CONT, &zero, 1, f));
                    lastContFrameMs_ = nowMs;
                    pushEvent(LaserEvent::CONT_RESTARTED);
                } else {
                    state_ = State::IDLE;
                }
            }
            break;

        case State::STOPPING:
            if (nowMs - stopSentMs_ >= CONT_STALL_MS) {
                state_ = State::IDLE;
                pushEvent(LaserEvent::STOP_REPORT);
            }
            break;

        case State::RESET_LOW:
            if (nowMs - stateSinceMs_ >= RESET_LOW_MS) {
#if HAS_LASER_ENA
                digitalWrite(PIN_LASER_ENA, HIGH);
#endif
                state_ = State::RESET_BOOT;
                stateSinceMs_ = nowMs;
            }
            break;

        case State::RESET_BOOT:
            if (nowMs - stateSinceMs_ >= RESET_BOOT_MS) {
                // Drop whatever the module sent while booting.
                parser_.flush();
                Parser::Event ev;
                while (parser_.next(ev)) dump("RX!", nowMs, ev.frame.raw, ev.frame.len);
                state_ = State::IDLE;
                pushEvent(LaserEvent::RESET_DONE);
            }
            break;
    }
}

void LaserM01::handleFrame(const Frame& f) {
    if (isWriteEcho(f)) {
        ackFunc_ = f.func;
        decodeWord(f, ackData_);
        // A single-shot request waits for its result frame, not for an echo.
        if (state_ == State::WAIT_REPLY && f.func == expectFunc_ && !isMeasurementFunc(f.func)) {
            state_ = State::IDLE;
        }
        pushEvent(LaserEvent::ACK);
        return;
    }

    if (isMeasurementFrame(f)) {
        // Window end: read first, before any decoding or bookkeeping.
        const int32_t stampAfter = stamp();
        const int32_t stampBefore = winStartStamp_;
        const uint32_t tReqMs = winStartMs_;
        // In continuous mode this frame also starts the next window.
        winStartStamp_ = stampAfter;
        winStartMs_ = nowMs_;
        Measurement m;
        if (!decodeMeasurement(f, m)) {
            pushEvent(LaserEvent::BAD_FRAME);
            return;
        }
        if (state_ == State::CONTINUOUS) {
            lastContFrameMs_ = nowMs_;
        } else if (state_ == State::STOPPING) {
            stopFrames_++;
            stopLastDelayMs_ = nowMs_ - stopSentMs_;
        } else if (state_ == State::WAIT_REPLY && isMeasurementFunc(expectFunc_)) {
            state_ = State::IDLE;
        } else {
            // Nobody asked for it: the module is probably still streaming.
            pushEvent(LaserEvent::UNSOLICITED);
        }

        if (measCount_ == MEAS_QUEUE) {  // drop the oldest, keep the newest
            measHead_ = (measHead_ + 1) % MEAS_QUEUE;
            measCount_--;
        }
        LaserMeasurement& out = meas_[(measHead_ + measCount_) % MEAS_QUEUE];
        out.seq = seq_++;
        out.tReqMs = tReqMs;
        out.tRxMs = nowMs_;
        out.stampBefore = stampBefore;
        out.stampAfter = stampAfter;
        out.distMm = m.distMm;
        out.signal = m.signal;
        out.func = m.func;
        measCount_++;
        return;
    }

    bool ok = false;
    switch (f.func) {
        case FUNC_TEMP:
            ok = decodeTemperature(f, lastTempDeciC);
            if (ok) lastTempMs = nowMs_;
            break;
        case FUNC_VOLTAGE:
            ok = decodeVoltage(f, lastVoltageMv);
            if (ok) lastVoltageMs = nowMs_;
            break;
        case FUNC_STATUS:
            ok = decodeWord(f, lastStatus);
            if (ok) lastStatusMs = nowMs_;
            break;
        default:
            ok = decodeWord(f, lastWord);
            if (ok) lastFunc = f.func;
            break;
    }
    if (state_ == State::WAIT_REPLY && f.func == expectFunc_) state_ = State::IDLE;
    if (ok) replyFunc_ = f.func;
    pushEvent(ok ? LaserEvent::REPLY : LaserEvent::BAD_FRAME);
}

// -------------------------------------------------------------- requests

void LaserM01::send(const uint8_t* frame, size_t len) {
    if (len == 0) return;
    dump("TX", millis(), frame, len);
    // write() only copies into the TX FIFO; no flush(), which would block.
    uart_->write(frame, len);
}

void LaserM01::expect(uint16_t func, uint32_t timeoutMs) {
    expectFunc_ = func;
    deadlineMs_ = millis() + timeoutMs;
    state_ = State::WAIT_REPLY;
}

bool LaserM01::sendRead(uint16_t func, uint32_t timeoutMs) {
    if (state_ != State::IDLE) return false;
    uint8_t f[MAX_FRAME];
    send(f, buildRead(LASER_ADDR, func, f));
    expect(func, timeoutMs);
    return true;
}

bool LaserM01::sendWrite(uint16_t func, uint16_t value, uint32_t timeoutMs) {
    if (state_ != State::IDLE) return false;
    uint8_t f[MAX_FRAME];
    const size_t len = buildWrite(LASER_ADDR, func, &value, 1, f);
    if (isMeasurementFunc(func)) markWindowStart(millis());  // right before the UART write
    send(f, len);
    expect(func, timeoutMs);
    return true;
}

bool LaserM01::requestSingle()        { return sendWrite(FUNC_MEAS_SINGLE, 0, SINGLE_TIMEOUT_MS); }
bool LaserM01::requestSingleLegacy()  { return sendWrite(FUNC_MEAS_RESULT, 0, SINGLE_TIMEOUT_MS); }
bool LaserM01::setLaser(bool on)      { return sendWrite(FUNC_LASER, on ? 1 : 0, REG_TIMEOUT_MS); }
bool LaserM01::requestStatus()        { return sendRead(FUNC_STATUS, REG_TIMEOUT_MS); }
bool LaserM01::requestTemperature()   { return sendRead(FUNC_TEMP, REG_TIMEOUT_MS); }
bool LaserM01::requestVoltage()       { return sendRead(FUNC_VOLTAGE, REG_TIMEOUT_MS); }
bool LaserM01::requestVersion(uint16_t func) { return sendRead(func, REG_TIMEOUT_MS); }

bool LaserM01::startContinuous() {
    if (state_ != State::IDLE) return false;
    uint8_t f[MAX_FRAME];
    const uint16_t zero = 0;
    const size_t len = buildWrite(LASER_ADDR, FUNC_MEAS_CONT, &zero, 1, f);
    markWindowStart(millis());
    send(f, len);
    state_ = State::CONTINUOUS;
    lastContFrameMs_ = millis();
    return true;
}

bool LaserM01::stopContinuous() {
    if (state_ != State::CONTINUOUS) return false;
    uint8_t f[MAX_FRAME];
    size_t len = 0;
    uint16_t value = 0;
    switch (stopMethod_) {
        case StopMethod::STOP_BYTE:
            f[0] = 0x58;
            len = 1;
            break;
        case StopMethod::SINGLE_SHOT:
            len = buildWrite(LASER_ADDR, FUNC_MEAS_SINGLE, &value, 1, f);
            break;
        case StopMethod::STATUS_READ:
            len = buildRead(LASER_ADDR, FUNC_STATUS, f);
            break;
        case StopMethod::LASER_OFF:
        case StopMethod::COUNT:
            len = buildWrite(LASER_ADDR, FUNC_LASER, &value, 1, f);
            break;
    }
    send(f, len);
    state_ = State::STOPPING;
    stopSentMs_ = millis();
    stopFrames_ = 0;
    stopLastDelayMs_ = 0;
    return true;
}

const char* LaserM01::stopMethodName(StopMethod m) {
    switch (m) {
        case StopMethod::STOP_BYTE:   return "stop byte 0x58";
        case StopMethod::SINGLE_SHOT: return "single shot 0x0020";
        case StopMethod::STATUS_READ: return "status read 0x0000";
        case StopMethod::LASER_OFF:   return "laser off 0x01BE";
        case StopMethod::COUNT:       break;
    }
    return "?";
}

bool LaserM01::reset() {
#if HAS_LASER_ENA
    digitalWrite(PIN_LASER_ENA, LOW);
    state_ = State::RESET_LOW;
    stateSinceMs_ = millis();
    return true;
#else
    return false;
#endif
}

// ---------------------------------------------------------------- output

bool LaserM01::takeMeasurement(LaserMeasurement& out) {
    if (measCount_ == 0) return false;
    out = meas_[measHead_];
    measHead_ = (measHead_ + 1) % MEAS_QUEUE;
    measCount_--;
    return true;
}

void LaserM01::pushEvent(LaserEvent e) {
    if (evCount_ == EVENT_QUEUE) return;  // caller is not draining; drop newest
    events_[(evHead_ + evCount_) % EVENT_QUEUE] = e;
    evCount_++;
}

bool LaserM01::takeEvent(LaserEvent& out) {
    if (evCount_ == 0) return false;
    out = events_[evHead_];
    evHead_ = (evHead_ + 1) % EVENT_QUEUE;
    evCount_--;
    return true;
}

const char* LaserM01::busyReason() const {
    switch (state_) {
        case State::IDLE:       return "";
        case State::WAIT_REPLY: return "waiting for a reply";
        case State::CONTINUOUS: return "continuous mode, X to stop";
        case State::STOPPING:   return "stopping continuous mode, watching for frames";
        case State::RESET_LOW:
        case State::RESET_BOOT: return "reset in progress";
    }
    return "";
}

void LaserM01::dump(const char* tag, uint32_t tMs, const uint8_t* bytes, size_t len) {
    if (!hexDump_ || !log_) return;
    log_->printf("# %s t=%lu", tag, static_cast<unsigned long>(tMs));
    for (size_t i = 0; i < len; ++i) log_->printf(" %02X", bytes[i]);
    log_->println();
}
