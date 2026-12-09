#include "Console.h"

#include <cerrno>

#include "App.h"
#include "PocScan.h"
#include "SampleFormat.h"

static const char* headerMode_ = nullptr;  // mode of the last #H line

void printHeader(const char* mode, int32_t stepUsteps, int32_t settleMs, int32_t repeats) {
    char buf[128];
    const sample::Header h{FW_VERSION, mode, stepUsteps, settleMs, repeats};
    if (sample::formatHeader(buf, sizeof buf, h) == 0) {
        Serial.println("# header too long");
        return;
    }
    Serial.println(buf);
    Serial.println(sample::COLUMNS_LINE);
    headerMode_ = mode;
}

void ensureHeader(const char* mode) {
    if (headerMode_ == nullptr || strcmp(headerMode_, mode) != 0) printHeader(mode, -1, -1, -1);
}

bool checkEncoderFilter(uint32_t ticMaxSpeed, bool printOk) {
    // Tic speed unit: microsteps per 10000 s.
    const uint32_t ticMax = ticMaxSpeed / 10000;
    const bool ok = ticMaxSpeed <= uint64_t(encMaxUstepsPerSec()) * 10000;
    if (!ok) {
        Serial.printf("# WARNING encoder filter too long for Tic max_speed %lu ustep/s (filter limit %lu ustep/s)\n",
                      static_cast<unsigned long>(ticMax), static_cast<unsigned long>(encMaxUstepsPerSec()));
    } else if (printOk) {
        Serial.printf("# encoder filter ok for Tic max_speed %lu ustep/s (limit %lu)\n",
                      static_cast<unsigned long>(ticMax), static_cast<unsigned long>(encMaxUstepsPerSec()));
    }
    return ok;
}

void printLaserBusy() { Serial.printf("# laser busy (%s)\n", laser.busyReason()); }

void printMotorRefused(Motor::Result r) {
    if (r == Motor::Result::OUT_OF_LIMITS) {
        Serial.printf("# motor refused: out of limits (%ld..%ld)\n", static_cast<long>(MOTOR_LIMIT_MIN),
                      static_cast<long>(MOTOR_LIMIT_MAX));
    } else {
        Serial.printf("# motor refused: %s\n", Motor::resultText(r));
    }
}

void zeroReference(const char* source) {
    if (pocscan::active()) {
        Serial.printf("# zero refused (%s): continuous scan running\n", source);
        return;
    }
    const long encBefore = encCount();
    const long posBefore = static_cast<long>(motor.position());
    const Motor::Result r = motor.setZero();
    if (r == Motor::Result::BUSY) {
        Serial.printf("# zero refused (%s): motor moving\n", source);
        return;
    }
    if (r != Motor::Result::OK && r != Motor::Result::NO_TIC) {
        Serial.printf("# zero refused (%s): %s\n", source, Motor::resultText(r));
        return;
    }
    encoder.setCount(0);  // right after the Tic, so both refer to the same shaft position
    if (r == Motor::Result::NO_TIC) {
        Serial.printf("# zero set (%s), encoder only (no Tic) enc_before=%ld\n", source, encBefore);
    } else {
        Serial.printf("# zero set (%s) enc_before=%ld pos_before=%ld\n", source, encBefore, posBefore);
    }
}

// Prints the result of a motor command; returns true on OK.
static bool motorReport(Motor::Result r, const char* what) {
    if (r != Motor::Result::OK) {
        printMotorRefused(r);
        return false;
    }
    Serial.printf("# motor %s pos=%ld enc=%ld\n", what, static_cast<long>(motor.position()), encCount());
    return true;
}

void printHelp() {
    Serial.println("# Commands are lines: type and press Enter.");
    Serial.println("# Laser:  Q=single(0x20)  P=single(PoC 0x22 write)  C=continuous (laser + motor)  X=stop continuous (laser + motor)");
    Serial.println("#         L=laser on  K=laser off  R=reset (ENA)  T=temp  V=voltage  E=status  I=versions  H=hex dump  (S = same as X)");
    Serial.printf("# Motor:  en / de = energize / de-energize   mv <n> = move by n usteps   mt <pos> = move to pos (%ld..%ld)\n",
                  static_cast<long>(MOTOR_LIMIT_MIN), static_cast<long>(MOTOR_LIMIT_MAX));
    Serial.println("#         stop = halt and hold   zero = encoder + Tic position = 0 (also the zero button)   ms = motor status");
    Serial.println("# Test:   Z=cycle the method X uses to stop continuous mode");
    Serial.println("# Misc:   M=max loop period  ?=help");
}


static void handleLetterCommand(char c) {
    bool ok = true;
    switch (toupper(static_cast<unsigned char>(c))) {
        case 'Q':
        case 'P':
            ensureHeader("single");
            ok = toupper(static_cast<unsigned char>(c)) == 'Q' ? laser.requestSingle() : laser.requestSingleLegacy();
            break;
        case 'C': pocscan::start(); break;
        case 'X':
        case 'S':
            pocscan::stop();
            break;
        case 'Z': {  // test aid: choose how X stops continuous mode
            const auto next = static_cast<uint8_t>(laser.stopMethod()) + 1;
            laser.setStopMethod(static_cast<StopMethod>(next % static_cast<uint8_t>(StopMethod::COUNT)));
            Serial.printf("# stop method: %s\n", LaserM01::stopMethodName(laser.stopMethod()));
            break;
        }
        case 'L': ok = laser.setLaser(true); break;
        case 'K': ok = laser.setLaser(false); break;
        case 'R':
            if (!laser.reset()) Serial.println("# laser power-cycle not available on this board");
            break;
        case 'T': ok = laser.requestTemperature(); break;
        case 'V': ok = laser.requestVoltage(); break;
        case 'E': ok = laser.requestStatus(); break;
        case 'I': ok = laser.requestVersion(m01::FUNC_HW_VER); break;  // SW version follows on reply
        case 'H':
            laser.setHexDump(!laser.hexDump());
            Serial.printf("# hex dump %s\n", laser.hexDump() ? "on" : "off");
            break;
        case 'M':
            Serial.printf("# max loop period %lu us\n", static_cast<unsigned long>(takeLoopMaxUs()));
            break;
        case '?': printHelp(); break;
        default: Serial.printf("# unknown command '%c' (? = help)\n", c); break;
    }
    if (!ok) printLaserBusy();
}

static void printMotorStatus() {
    Serial.printf("# home_sw=%s enc=%ld\n", homeSwitch.pressed() ? "pressed" : "released", encCount());
    Motor::Status s;
    if (!motor.readStatus(s)) {
        Serial.println("# motor: no Tic on I2C");
        return;
    }
    Serial.printf("# motor state=%s pos=%ld target=%ld energized=%d position_uncertain=%d op_state=%u enc=%ld\n",
                  Motor::stateName(motor.state()), static_cast<long>(s.currentPos), static_cast<long>(s.targetPos),
                  s.energized ? 1 : 0, s.positionUncertain ? 1 : 0, s.operationState, encCount());
    Serial.printf("# motor errors=0x%04X occurred=0x%08lX i2c_err=%u step_mode=%u%s cmd_timeout=%u ms%s limits=%ld..%ld\n",
                  s.errorStatus, static_cast<unsigned long>(s.errorsOccurred), s.i2cError, s.stepMode,
                  motor.stepModeOk() ? "" : " (MISMATCH)", static_cast<unsigned>(motor.cmdTimeoutMs()),
                  motor.cmdTimeoutMs() == 0 ? "" : " (MUST BE 0)", static_cast<long>(MOTOR_LIMIT_MIN),
                  static_cast<long>(MOTOR_LIMIT_MAX));
    // Tic units: speed in microsteps per 10000 s, acceleration in microsteps per 100 s^2.
    Serial.printf("# motor max_speed=%lu.%04lu ustep/s max_accel=%lu.%02lu max_decel=%lu.%02lu ustep/s2 vin=%u mV current_limit=%u mA\n",
                  static_cast<unsigned long>(s.maxSpeed / 10000), static_cast<unsigned long>(s.maxSpeed % 10000),
                  static_cast<unsigned long>(s.maxAccel / 100), static_cast<unsigned long>(s.maxAccel % 100),
                  static_cast<unsigned long>(s.maxDecel / 100), static_cast<unsigned long>(s.maxDecel % 100),
                  s.vinMv, s.currentLimitMa);
    Serial.printf("# encoder filter=%u cycles (%lu ns)\n", static_cast<unsigned>(ENC_FILTER_APB_CYCLES),
                  static_cast<unsigned long>(encFilterNs()));
    checkEncoderFilter(s.maxSpeed, true);
}


static bool parseInt(const char* str, int32_t& out) {
    if (str == nullptr || *str == '\0') return false;
    char* end = nullptr;
    errno = 0;
    const long v = strtol(str, &end, 10);
    if (errno != 0 || *end != '\0' || v < INT32_MIN || v > INT32_MAX) return false;
    out = static_cast<int32_t>(v);
    return true;
}

static void handleWordCommand(char* line) {
    char* cmd = strtok(line, " \t");
    char* arg = strtok(nullptr, " \t");
    char* extra = strtok(nullptr, " \t");
    if (cmd == nullptr) return;
    for (char* p = cmd; *p; ++p) *p = static_cast<char>(tolower(static_cast<unsigned char>(*p)));

    const bool needsArg = strcmp(cmd, "mv") == 0 || strcmp(cmd, "mt") == 0;
    if (extra != nullptr || (needsArg && arg == nullptr) || (!needsArg && arg != nullptr)) {
        Serial.printf("# bad arguments for '%s' (? = help)\n", cmd);
        return;
    }

    if (strcmp(cmd, "en") == 0) {
        motorReport(motor.energize(), "energized");
    } else if (strcmp(cmd, "de") == 0) {
        pocscan::cancel();
        motorReport(motor.deenergize(), "de-energized");
    } else if (needsArg) {
        int32_t n = 0;
        if (!parseInt(arg, n)) {
            Serial.printf("# bad number '%s'\n", arg);
            return;
        }
        const bool rel = cmd[1] == 'v';
        const Motor::Result r = rel ? motor.moveBy(n) : motor.moveTo(n);
        if (r == Motor::Result::OK) {
            Serial.printf("# motor move start pos=%ld target=%ld enc=%ld\n", static_cast<long>(motor.position()),
                          static_cast<long>(motor.target()), encCount());
        } else {
            printMotorRefused(r);
        }
    } else if (strcmp(cmd, "stop") == 0) {
        pocscan::cancel();
        motorReport(motor.stop(), "stopped, holding");
    } else if (strcmp(cmd, "zero") == 0) {
        zeroReference("command");
    } else if (strcmp(cmd, "ms") == 0) {
        printMotorStatus();
    } else {
        Serial.printf("# unknown command '%s' (? = help)\n", cmd);
    }
}


void consolePoll() {
    static char line[64];
    static size_t len = 0;
    static bool overflow = false;
    while (Serial.available()) {
        const char c = static_cast<char>(Serial.read());
        if (c == '\r' || c == '\n') {
            if (overflow) {
                Serial.println("# command line too long, ignored");
            } else if (len > 0) {
                line[len] = '\0';
                // Trim spaces so "q " still counts as one letter.
                char* start = line;
                while (*start == ' ' || *start == '\t') ++start;
                char* end = line + len;
                while (end > start && (end[-1] == ' ' || end[-1] == '\t')) *--end = '\0';
                if (end - start == 1) {
                    handleLetterCommand(*start);
                } else if (end > start) {
                    handleWordCommand(start);
                }
            }
            len = 0;
            overflow = false;
        } else if (c == '\b' || c == 0x7F) {
            // The PlatformIO monitor sends the line raw, including backspace/DEL.
            if (len > 0 && !overflow) --len;
        } else if (len < sizeof(line) - 1) {
            line[len++] = c;
        } else {
            overflow = true;
        }
    }
}
