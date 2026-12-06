// ===== Laser scanner: M01 laser + Tic T825 stepper + HEDM-5500 encoder =====
// Hardware constants: include/hw_config.h
// Laser protocol: lib/M01Protocol, non-blocking driver: src/LaserM01.h
//
// loop() never blocks. Serial commands are single characters (a line protocol
// comes with roadmap 1.4). Every line that is not a sample starts with '#'.

#include <Arduino.h>
#include <ESP32Encoder.h>

#include "LaserM01.h"
#include "TicManager.h"
#include "hw_config.h"

HardwareSerial LZR(2);
LaserM01 laser;
ESP32Encoder encoder;
TicManager ticManager(TIC_I2C_ADDR);

// Loop timing statistics, for checking that nothing blocks (command 'M').
static uint32_t loopPrevUs = 0;
static uint32_t loopMaxUs = 0;

static void printHelp() {
    Serial.println("# Laser:  Q=single(0x20)  P=single(PoC 0x22 write)  C=continuous (laser + motor)  X=stop continuous (laser + motor)");
    Serial.println("#         L=laser on  K=laser off  R=reset (ENA)  T=temp  V=voltage  E=status  I=versions  H=hex dump");
    Serial.println("# Motor:  W=move -100  D=step  (S = same as X)");
    Serial.println("# Test:   Z=cycle the method X uses to stop continuous mode");
    Serial.println("# Misc:   M=max loop period  ?=help");
}

static void busy() { Serial.printf("# laser busy (%s)\n", laser.busyReason()); }

// Ends a continuous scan: laser and motor together.
static void stopContinuous() {
    const bool laserWasCont = laser.isContinuous();
    const bool motorWasCont = ticManager.isContinuous();
    if (!laserWasCont && !motorWasCont) {
        Serial.println("# not in continuous mode");
        return;
    }
    if (motorWasCont) ticManager.endContinuous();
    if (laserWasCont) {
        laser.stopContinuous();
        Serial.printf("# continuous stop sent (%s), watching for frames for %lu ms\n",
                      LaserM01::stopMethodName(laser.stopMethod()),
                      static_cast<unsigned long>(LaserM01::CONT_STALL_MS));
    } else {
        Serial.println("# motor continuous mode stopped");
    }
}

static void handleSerialCommand() {
    if (!Serial.available()) return;
    const char c = toupper(static_cast<unsigned char>(Serial.read()));
    bool ok = true;
    switch (c) {
        case 'Q': ok = laser.requestSingle(); break;
        case 'P': ok = laser.requestSingleLegacy(); break;
        case 'C':
            ok = laser.startContinuous();
            if (ok) {
                Serial.println("# continuous mode started");
                ticManager.requestMove(REQUEST_CONTINUOUS, 1);
            }
            break;
        case 'X':
        case 'S':
            stopContinuous();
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
        case 'W': ticManager.requestMove(REQUEST_MOVE, -100); break;
        case 'D': ticManager.doStep(); break;
        case 'M':
            Serial.printf("# max loop period %lu us\n", static_cast<unsigned long>(loopMaxUs));
            loopMaxUs = 0;
            break;
        case '?': printHelp(); break;
        default: break;  // ignore CR/LF and unknown keys
    }
    if (!ok) busy();
}

static void printReply(uint16_t func) {
    switch (func) {
        case m01::FUNC_TEMP: {
            const int t = laser.lastTempDeciC;
            Serial.printf("# laser temp %s%d.%d C\n", t < 0 ? "-" : "", abs(t) / 10, abs(t) % 10);
            break;
        }
        case m01::FUNC_VOLTAGE:
            Serial.printf("# laser voltage %u mV\n", laser.lastVoltageMv);
            break;
        case m01::FUNC_STATUS:
            Serial.printf("# laser status 0x%04X\n", laser.lastStatus);
            break;
        case m01::FUNC_HW_VER:
            Serial.printf("# laser hw version %04X\n", laser.lastWord);
            laser.requestVersion(m01::FUNC_SW_VER);  // second half of 'I'
            break;
        case m01::FUNC_SW_VER:
            Serial.printf("# laser sw version %04X\n", laser.lastWord);
            break;
        default:
            Serial.printf("# laser reply func=0x%04X data=0x%04X\n", func, laser.lastWord);
            break;
    }
}

static void handleLaserOutputs() {
    LaserMeasurement m;
    while (laser.takeMeasurement(m)) {
        const long enc = static_cast<long>(encoder.getCount());
        // Temporary format until roadmap 1.4 defines the sample line.
        // sig=-1 means bytes 10-11 were not valid BCD.
        Serial.printf("# M seq=%lu t=%lu dist_mm=%lu sig=%d func=0x%04X enc=%ld\n",
                      static_cast<unsigned long>(m.seq), static_cast<unsigned long>(m.tRxMs),
                      static_cast<unsigned long>(m.distMm),
                      m.signal == m01::SIGNAL_INVALID ? -1 : static_cast<int>(m.signal), m.func, enc);
        // PoC scan (roadmap phase 4, variant A): step on every continuous frame.
        if (laser.isContinuous()) ticManager.doStep();
    }

    LaserEvent e;
    while (laser.takeEvent(e)) {
        switch (e) {
            case LaserEvent::TIMEOUT:
                Serial.printf("# laser timeout, func=0x%04X\n", laser.lastTimeoutFunc());
                break;
            case LaserEvent::CONT_STALLED:
                Serial.println("# continuous mode stalled");
                break;
            case LaserEvent::CONT_RESTARTED:
                Serial.println("# continuous mode restarted");
                break;
            case LaserEvent::BAD_FRAME: {
                const auto& s = laser.parserStats();
                Serial.printf("# laser bad frame (bad_cs=%lu overflow=%lu truncated=%lu junk=%lu)\n",
                              static_cast<unsigned long>(s.badChecksum), static_cast<unsigned long>(s.overflow),
                              static_cast<unsigned long>(s.truncated), static_cast<unsigned long>(s.junkBytes));
                break;
            }
            case LaserEvent::RESET_DONE:
                Serial.println("# laser reset done");
                break;
            case LaserEvent::REPLY:
                printReply(laser.lastReplyFunc());
                break;
            case LaserEvent::STOP_REPORT:
                if (laser.stopFrames() == 0) {
                    Serial.printf("# continuous stop (%s): STOPPED, no frames after stop\n",
                                  LaserM01::stopMethodName(laser.stopMethod()));
                } else {
                    Serial.printf("# continuous stop (%s): %lu frame(s) after stop, last %lu ms after\n",
                                  LaserM01::stopMethodName(laser.stopMethod()),
                                  static_cast<unsigned long>(laser.stopFrames()),
                                  static_cast<unsigned long>(laser.stopLastFrameDelayMs()));
                }
                break;
            case LaserEvent::UNSOLICITED:
                Serial.println("# laser frame without a request (module still streaming?)");
                break;
            case LaserEvent::ACK:
                Serial.printf("# laser ack func=0x%04X data=0x%04X\n", laser.lastAckFunc(), laser.lastAckData());
                break;
        }
    }
}

void setup() {
    // A large TX buffer so that print bursts (hex dump, Tic messages) are queued
    // instead of blocking loop() while the UART drains at SERIAL_BAUD.
    Serial.setTxBufferSize(1024);
    Serial.begin(SERIAL_BAUD);
    laser.begin(LZR, Serial);
    laser.setAutoRestartContinuous(true);

    // Encoder outputs are driven through resistor dividers; GPIO34/35 have no internal pull-ups.
    pinMode(PIN_ENC_A, INPUT);
    pinMode(PIN_ENC_B, INPUT);
    encoder.attachFullQuad(PIN_ENC_A, PIN_ENC_B);
    encoder.setCount(0);

    ticManager.begin();
    ticManager.setLimits(-50, 2200);  // PoC limits, moved to config in roadmap 1.2

    Serial.println("\n# M01 ready");
    printHelp();
    loopPrevUs = micros();
}

void loop() {
    const uint32_t nowUs = micros();
    const uint32_t dt = nowUs - loopPrevUs;
    if (dt > loopMaxUs) loopMaxUs = dt;
    loopPrevUs = nowUs;

    ticManager.Run();
    laser.poll(millis());
    handleSerialCommand();
    handleLaserOutputs();
}
