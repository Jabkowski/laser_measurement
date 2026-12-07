// ===== Laser scanner: M01 laser + Tic T825 stepper + HEDM-5500 encoder =====
// Hardware constants: include/hw_config.h
// Laser protocol: lib/M01Protocol, non-blocking driver: src/LaserM01.h
//
// loop() never blocks. Serial commands: src/Console.h. Every output line that
// is not a sample starts with '#'.

#include <Arduino.h>
#include <ESP32Encoder.h>

#include "App.h"
#include "Console.h"
#include "PocScan.h"
#include "hw_config.h"

HardwareSerial LZR(2);
LaserM01 laser;
ESP32Encoder encoder;
Motor motor(TIC_I2C_ADDR);
HomeSwitch homeSwitch;

// Loop timing statistics, for checking that nothing blocks (command 'M').
static uint32_t loopPrevUs = 0;
static uint32_t loopMaxUs = 0;

uint32_t takeLoopMaxUs() {
    const uint32_t v = loopMaxUs;
    loopMaxUs = 0;
    return v;
}

static void handleMotorEvents() {
    MotorEvent e;
    while (motor.takeEvent(e)) {
        switch (e) {
            case MotorEvent::MOVE_DONE:
                if (!pocscan::active()) {  // continuous steps (one per frame) are not reported
                    Serial.printf("# motor move done pos=%ld t=%lu ms enc=%ld\n", static_cast<long>(motor.position()),
                                  static_cast<unsigned long>(motor.lastMoveMs()), encCount());
                }
                break;
            case MotorEvent::ERROR:
                pocscan::cancel();
                Serial.printf("# motor ERROR errors=0x%04X i2c_err=%u pos=%ld enc=%ld (see 'ms', recover with 'de')\n",
                              motor.lastErrorStatus(), motor.lastI2cError(), static_cast<long>(motor.position()),
                              encCount());
                break;
        }
    }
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
        const long enc = encCount();
        // Temporary format until roadmap 1.4 defines the sample line.
        // sig=-1 means bytes 10-11 were not valid BCD.
        Serial.printf("# M seq=%lu t=%lu dist_mm=%lu sig=%d func=0x%04X enc=%ld\n",
                      static_cast<unsigned long>(m.seq), static_cast<unsigned long>(m.tRxMs),
                      static_cast<unsigned long>(m.distMm),
                      m.signal == m01::SIGNAL_INVALID ? -1 : static_cast<int>(m.signal), m.func, enc);
        pocscan::onLaserFrame();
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

    motor.begin(Serial);

    homeSwitch.begin();
    if (homeSwitch.pressed()) Serial.println("# home switch pressed at boot");

    Serial.println("\n# M01 ready");
    printHelp();
    loopPrevUs = micros();
}

void loop() {
    const uint32_t nowUs = micros();
    const uint32_t dt = nowUs - loopPrevUs;
    if (dt > loopMaxUs) loopMaxUs = dt;
    loopPrevUs = nowUs;

    const uint32_t nowMs = millis();
    motor.poll(nowMs);
    laser.poll(nowMs);
    homeSwitch.poll(nowMs);
    if (homeSwitch.takePress()) zeroReference("button");
    consolePoll();
    handleMotorEvents();
    handleLaserOutputs();
}
