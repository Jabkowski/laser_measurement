#include "SampleFormat.h"

#include <stdio.h>

namespace sample {

const char* const COLUMNS_LINE = "#C,seq,t_req_ms,t_rx_ms,enc_before,enc_after,tic_pos,dist_mm,quality";

// snprintf result -> length, or 0 (with an empty buffer) if it did not fit.
static size_t finish(char* buf, size_t n, int len) {
    if (len < 0 || static_cast<size_t>(len) >= n) {
        if (n > 0) buf[0] = '\0';
        return 0;
    }
    return static_cast<size_t>(len);
}

size_t formatSample(char* buf, size_t n, const Sample& s) {
    const int len = snprintf(buf, n, "S,%lu,%lu,%lu,%ld,%ld,%ld,%lu,%ld", static_cast<unsigned long>(s.seq),
                             static_cast<unsigned long>(s.tReqMs), static_cast<unsigned long>(s.tRxMs),
                             static_cast<long>(s.encBefore), static_cast<long>(s.encAfter),
                             static_cast<long>(s.ticPos), static_cast<unsigned long>(s.distMm),
                             static_cast<long>(s.quality));
    return finish(buf, n, len);
}

// A parameter as text: the number, or "-" when negative (not used).
static const char* param(char* tmp, size_t n, int32_t v) {
    if (v < 0) return "-";
    snprintf(tmp, n, "%ld", static_cast<long>(v));
    return tmp;
}

size_t formatHeader(char* buf, size_t n, const Header& h) {
    char step[12], settle[12], repeats[12];
    const int len = snprintf(buf, n, "#H,fw=%s,mode=%s,step=%s,settle_ms=%s,repeats=%s", h.fw ? h.fw : "unknown",
                             h.mode ? h.mode : "-", param(step, sizeof step, h.stepUsteps),
                             param(settle, sizeof settle, h.settleMs), param(repeats, sizeof repeats, h.repeats));
    return finish(buf, n, len);
}

}  // namespace sample
