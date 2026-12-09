// Machine-readable serial output (roadmap 1.4). Hardware-independent.
// Unit tests: test/test_sample_format (pio test -e native).
//
// Line types (every line that is not a sample starts with '#'):
//   S,<seq>,<t_req_ms>,<t_rx_ms>,<enc_before>,<enc_after>,<tic_pos>,<dist_mm>,<quality>
//   #H,fw=<ver>,mode=<mode>,step=<n>,settle_ms=<n>,repeats=<n>   scan parameters ('-' = not used)
//   #C,seq,t_req_ms,...                                         column names of the S line
//   # <free text>                                               debug / log
//
// Sample fields:
//   seq         laser measurement counter since boot
//   t_req_ms    millis() when the measurement window started: the request was
//               sent (single shot), or the previous frame arrived (continuous mode)
//   t_rx_ms     millis() when the result frame was complete
//   enc_before  encoder count at t_req_ms
//   enc_after   encoder count at t_rx_ms
//   tic_pos     Tic position (microsteps) when the sample was printed
//   dist_mm     distance in mm
//   quality     signal strength from frame bytes 10-11, -1 if not valid BCD
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace sample {

struct Sample {
    uint32_t seq;
    uint32_t tReqMs;
    uint32_t tRxMs;
    int32_t encBefore;
    int32_t encAfter;
    int32_t ticPos;
    uint32_t distMm;
    int32_t quality;
};

// Scan parameters for the #H line. A negative number is printed as '-' (not used).
struct Header {
    const char* fw;
    const char* mode;
    int32_t stepUsteps;
    int32_t settleMs;
    int32_t repeats;
};

constexpr int32_t QUALITY_INVALID = -1;

// The #C line, without a line ending.
extern const char* const COLUMNS_LINE;

// Each writes one line without a line ending into buf (always NUL-terminated if
// n > 0). Returns the line length, or 0 if it does not fit in n - 1 characters.
size_t formatSample(char* buf, size_t n, const Sample& s);
size_t formatHeader(char* buf, size_t n, const Header& h);

}  // namespace sample
