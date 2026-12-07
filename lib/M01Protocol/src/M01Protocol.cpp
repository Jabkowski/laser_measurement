#include "M01Protocol.h"

#include <string.h>

namespace m01 {

uint8_t checksum(const uint8_t* frame, size_t len) {
    uint32_t sum = 0;
    for (size_t i = 1; i + 1 < len; ++i) sum += frame[i];
    return static_cast<uint8_t>(sum);
}

bool checksumOk(const uint8_t* frame, size_t len) {
    if (len < 3) return false;
    return checksum(frame, len) == frame[len - 1];
}

bool bcdToU32(const uint8_t* bytes, size_t n, uint32_t& out) {
    uint32_t v = 0;
    for (size_t i = 0; i < n; ++i) {
        uint8_t hi = bytes[i] >> 4;
        uint8_t lo = bytes[i] & 0x0F;
        if (hi > 9 || lo > 9) return false;
        v = v * 100 + hi * 10 + lo;
    }
    out = v;
    return true;
}

bool isMeasurementFunc(uint16_t func) {
    return func == FUNC_MEAS_SINGLE || func == FUNC_MEAS_CONT || func == FUNC_MEAS_RESULT;
}

size_t buildRead(uint8_t addr, uint16_t func, uint8_t* out) {
    out[0] = HEAD;
    out[1] = RW_READ | (addr & 0x7F);
    out[2] = static_cast<uint8_t>(func >> 8);
    out[3] = static_cast<uint8_t>(func);
    out[4] = 0;
    out[4] = checksum(out, 5);
    return 5;
}

size_t buildWrite(uint8_t addr, uint16_t func, const uint16_t* words, size_t nWords, uint8_t* out) {
    const size_t len = 7 + 2 * nWords;
    if (len > MAX_FRAME) return 0;
    out[0] = HEAD;
    out[1] = addr & 0x7F;
    out[2] = static_cast<uint8_t>(func >> 8);
    out[3] = static_cast<uint8_t>(func);
    out[4] = static_cast<uint8_t>(nWords >> 8);
    out[5] = static_cast<uint8_t>(nWords);
    for (size_t i = 0; i < nWords; ++i) {
        out[6 + 2 * i] = static_cast<uint8_t>(words[i] >> 8);
        out[7 + 2 * i] = static_cast<uint8_t>(words[i]);
    }
    out[len - 1] = 0;
    out[len - 1] = checksum(out, len);
    return len;
}

// ---------------------------------------------------------------- Parser

void Parser::feed(uint8_t b) { feedByte(b); }

void Parser::feedByte(uint8_t b) {
    if (pos_ == 0) {
        if (b != HEAD) {
            junk_[junkLen_++] = b;
            stats_.junkBytes++;
            if (junkLen_ == MAX_FRAME) flushJunk();
            return;
        }
        flushJunk();
        buf_[pos_++] = b;
        expected_ = 0;
        return;
    }

    buf_[pos_++] = b;

    if (pos_ == 6) {
        expected_ = expectedLength();
        if (expected_ > MAX_FRAME) {
            stats_.overflow++;
            emit(EventType::OVERFLOW, buf_, pos_);
            resyncAfter(1);
            return;
        }
    }

    if (pos_ >= 6 && pos_ == expected_) {
        if (checksumOk(buf_, pos_)) {
            stats_.frames++;
            emit(EventType::FRAME, buf_, pos_);
            pos_ = 0;
            expected_ = 0;
        } else {
            stats_.badChecksum++;
            emit(EventType::BAD_CHECKSUM, buf_, pos_);
            resyncAfter(1);
        }
    }
}

size_t Parser::expectedLength() const {
    const uint16_t func  = static_cast<uint16_t>((buf_[2] << 8) | buf_[3]);
    const uint16_t count = static_cast<uint16_t>((buf_[4] << 8) | buf_[5]);
    (void)func;
    if (count == MEAS_FRAME_COUNT) return MEAS_FRAME_LEN;  // result frame, whatever its func
    return 7 + 2 * static_cast<size_t>(count);
}

void Parser::resyncAfter(size_t from) {
    // The frame starting at buf_[0] was bad. A real frame may start at a later
    // 0xAA inside the buffered bytes, so feed them through the parser again.
    uint8_t tmp[MAX_FRAME];
    const size_t n = pos_ > from ? pos_ - from : 0;
    memcpy(tmp, buf_ + from, n);
    pos_ = 0;
    expected_ = 0;
    for (size_t i = 0; i < n; ++i) feedByte(tmp[i]);
}

void Parser::flush() {
    if (pos_ > 0) {
        stats_.truncated++;
        emit(EventType::TRUNCATED, buf_, pos_);
        pos_ = 0;
        expected_ = 0;
    }
    flushJunk();
}

void Parser::flushJunk() {
    if (junkLen_ == 0) return;
    emit(EventType::JUNK, junk_, junkLen_);
    junkLen_ = 0;
}

void Parser::emit(EventType type, const uint8_t* raw, size_t len) {
    if (qCount_ == QUEUE_LEN) {
        stats_.droppedEvents++;
        return;
    }
    Event& ev = queue_[(qHead_ + qCount_) % QUEUE_LEN];
    ev.type = type;
    Frame& f = ev.frame;
    memset(&f, 0, sizeof(f));
    f.len = static_cast<uint8_t>(len);
    memcpy(f.raw, raw, len);
    if (type != EventType::JUNK && len >= 4) {
        f.read = (raw[1] & RW_READ) != 0;
        f.addr = raw[1] & 0x7F;
        f.func = static_cast<uint16_t>((raw[2] << 8) | raw[3]);
        if (len >= 6) f.count = static_cast<uint16_t>((raw[4] << 8) | raw[5]);
    }
    qCount_++;
}

bool Parser::next(Event& ev) {
    if (qCount_ == 0) return false;
    ev = queue_[qHead_];
    qHead_ = (qHead_ + 1) % QUEUE_LEN;
    qCount_--;
    return true;
}

// -------------------------------------------------------------- Decoders

bool isMeasurementFrame(const Frame& f) {
    return f.len == MEAS_FRAME_LEN && f.count == MEAS_FRAME_COUNT;
}

bool decodeMeasurement(const Frame& f, Measurement& out) {
    if (!isMeasurementFrame(f)) return false;
    uint32_t dist;
    if (!bcdToU32(&f.raw[6], 4, dist)) return false;
    uint32_t sig;
    out.func = f.func;
    out.distMm = dist;
    out.signal = bcdToU32(&f.raw[10], 2, sig) ? static_cast<uint16_t>(sig) : SIGNAL_INVALID;
    return true;
}

bool isWriteEcho(const Frame& f) {
    return !f.read && f.len == 9 && f.count == 1;
}

bool decodeWord(const Frame& f, uint16_t& out) {
    if (f.len != 9 || f.count != 1) return false;
    out = static_cast<uint16_t>((f.raw[6] << 8) | f.raw[7]);
    return true;
}

bool decodeTemperature(const Frame& f, int16_t& deciCelsius) {
    if (f.func != FUNC_TEMP) return false;
    uint16_t w;
    if (!decodeWord(f, w)) return false;
    const uint8_t sign = w >> 12;
    if (sign > 1) return false;
    const uint8_t digits[2] = {static_cast<uint8_t>((w >> 8) & 0x0F), static_cast<uint8_t>(w)};
    uint32_t v;
    if (!bcdToU32(digits, 2, v)) return false;
    deciCelsius = static_cast<int16_t>(sign ? -static_cast<int32_t>(v) : static_cast<int32_t>(v));
    return true;
}

bool decodeVoltage(const Frame& f, uint16_t& millivolts) {
    if (f.func != FUNC_VOLTAGE) return false;
    uint16_t w;
    if (!decodeWord(f, w)) return false;
    const uint8_t digits[2] = {static_cast<uint8_t>(w >> 8), static_cast<uint8_t>(w)};
    uint32_t v;
    if (!bcdToU32(digits, 2, v)) return false;
    millivolts = static_cast<uint16_t>(v);
    return true;
}

}  // namespace m01
