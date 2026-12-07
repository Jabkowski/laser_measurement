// M01 laser rangefinder: binary UART protocol (frame building, parsing, decoding).
//
// Pure C++ with no Arduino dependency, so it can be unit-tested on the PC
// (pio test -e native). The Arduino-side driver is src/LaserM01.h.
//
// Frame layout (docs/vendor/m01/README.md, vendor pages 5-8):
//   AA | RW/addr | func_hi func_lo | count_hi count_lo | data... | checksum
//   RW bit (0x80): 0 = write to module, 1 = read from module. Address 0x00..0x7F.
//   checksum = 8-bit sum of all bytes after the 0xAA head, excluding the checksum.
// Read requests are only 5 bytes: AA | 0x80|addr | func_hi func_lo | checksum.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace m01 {

static constexpr uint8_t HEAD = 0xAA;
static constexpr uint8_t RW_READ = 0x80;

// Function codes (vendor page 5).
static constexpr uint16_t FUNC_STATUS       = 0x0000;  // system status / error code
static constexpr uint16_t FUNC_VOLTAGE      = 0x0006;  // input voltage, BCD mV
static constexpr uint16_t FUNC_TEMP         = 0x0007;  // board temperature, BCD 0.1 degC
static constexpr uint16_t FUNC_HW_VER       = 0x000A;
static constexpr uint16_t FUNC_SW_VER       = 0x000C;
static constexpr uint16_t FUNC_SERIAL_NUM   = 0x000E;
static constexpr uint16_t FUNC_MEAS_SINGLE  = 0x0020;
static constexpr uint16_t FUNC_MEAS_CONT    = 0x0021;
static constexpr uint16_t FUNC_MEAS_RESULT  = 0x0022;
static constexpr uint16_t FUNC_LASER        = 0x01BE;  // laser diode on/off

// Longest frame we accept. The longest observed frame is the 13-byte
// measurement result; anything longer is treated as corruption.
static constexpr size_t MAX_FRAME = 16;

// Measurement result frame as observed on hardware (not in the vendor docs):
//   AA <rw/addr> <func_hi func_lo> 00 04 <d3 d2 d1 d0> <s1 s0> <cs>
// The count field says 4 but 6 data bytes follow, so its length is fixed here.
// <func> is the code of the LAST COMMAND the module received, not a measurement
// code: after laser-off during continuous mode the frames carry 0x01BE. So a
// result frame is recognised by its shape (count = 4, 13 bytes), not by func.
// <s1 s0> is BCD; it drops from ~60-145 on a white wall to ~6-10 on black cloth,
// so it is taken to be signal strength (unitless). Test log 2026-12-06.
static constexpr size_t MEAS_FRAME_LEN = 13;
static constexpr uint16_t MEAS_FRAME_COUNT = 4;

uint8_t checksum(const uint8_t* frame, size_t len);  // over bytes [1 .. len-2]
bool checksumOk(const uint8_t* frame, size_t len);

// Decodes n packed-BCD bytes (big-endian). Returns false on a nibble > 9.
bool bcdToU32(const uint8_t* bytes, size_t n, uint32_t& out);

bool isMeasurementFunc(uint16_t func);

// Builders. `out` must hold at least MAX_FRAME bytes. They return the frame
// length, or 0 if the arguments do not fit in a frame.
size_t buildRead(uint8_t addr, uint16_t func, uint8_t* out);
size_t buildWrite(uint8_t addr, uint16_t func, const uint16_t* words, size_t nWords, uint8_t* out);

struct Frame {
    uint8_t raw[MAX_FRAME];
    uint8_t len;
    uint8_t addr;    // without the RW bit
    bool    read;    // RW bit was set
    uint16_t func;
    uint16_t count;  // the frame's count field, as sent
};

// Byte-at-a-time parser. Feed bytes with feed(), then drain events with next().
// Never blocks, never allocates.
class Parser {
public:
    enum class EventType : uint8_t {
        FRAME,         // valid frame, checksum OK
        BAD_CHECKSUM,  // complete frame with wrong checksum; raw bytes in frame
        OVERFLOW,      // header announced a frame longer than MAX_FRAME
        TRUNCATED,     // flush() dropped a partial frame (inter-byte gap timeout)
        JUNK,          // bytes received outside any frame (before a 0xAA head)
    };

    struct Event {
        EventType type;
        Frame frame;  // for non-FRAME events: raw/len hold the offending bytes
    };

    struct Stats {
        uint32_t frames;
        uint32_t badChecksum;
        uint32_t overflow;
        uint32_t truncated;
        uint32_t junkBytes;
        uint32_t droppedEvents;  // event queue was full
    };

    void feed(uint8_t b);
    // Drops a partial frame and emits pending junk. Call on an inter-byte gap.
    void flush();
    bool next(Event& ev);
    bool midFrame() const { return pos_ > 0; }
    bool pending() const { return pos_ > 0 || junkLen_ > 0; }  // something flush() would emit
    const Stats& stats() const { return stats_; }

private:
    void feedByte(uint8_t b);
    void emit(EventType type, const uint8_t* raw, size_t len);
    void flushJunk();
    void resyncAfter(size_t from);  // re-feed buf_[from..pos_) after a bad frame
    size_t expectedLength() const;

    static constexpr size_t QUEUE_LEN = 8;

    uint8_t buf_[MAX_FRAME] = {};
    size_t pos_ = 0;
    size_t expected_ = 0;

    uint8_t junk_[MAX_FRAME] = {};
    size_t junkLen_ = 0;

    Event queue_[QUEUE_LEN] = {};
    size_t qHead_ = 0;
    size_t qCount_ = 0;

    Stats stats_ = {};
};

// --- Decoders. Each returns false if the frame does not have the expected shape. ---

struct Measurement {
    uint16_t func;     // code of the last command the module received (see above)
    uint32_t distMm;   // bytes 6-9, BCD, mm
    uint16_t signal;   // bytes 10-11 decoded from BCD; SIGNAL_INVALID if not BCD
};
static constexpr uint16_t SIGNAL_INVALID = 0xFFFF;
bool isMeasurementFrame(const Frame& f);
bool decodeMeasurement(const Frame& f, Measurement& out);

// Acknowledge of a write command: the module echoes the 9-byte write frame
// (RW bit clear, count = 1). Observed for laser on/off (0x01BE) and continuous
// start (0x0021). A single measurement is not echoed; its result is the reply.
bool isWriteEcho(const Frame& f);

// Two-byte register replies (count = 1): AA 80 00 <func> 00 01 <hi> <lo> <cs>.
bool decodeWord(const Frame& f, uint16_t& out);
// Temperature: high nibble of the first byte = sign (1 = negative), other three
// nibbles = BCD in 0.1 degC. 0x0225 -> +225, 0x1015 -> -15.
bool decodeTemperature(const Frame& f, int16_t& deciCelsius);
// Voltage: 4 BCD digits in mV. 0x3225 -> 3225.
bool decodeVoltage(const Frame& f, uint16_t& millivolts);

}  // namespace m01
