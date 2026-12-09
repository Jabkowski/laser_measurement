// Hardware configuration: pins, bus addresses, baud rates, mechanical constants.
// This is the single place for hardware constants. Select the board with a
// PlatformIO environment, which defines one of the HW_* macros below:
//   [env:proto] -> HW_PROTO  (hand-wired prototype, current development target)
//   [env:pcb]   -> HW_PCB    (dedicated PCB, not assembled yet; env not created yet)
#pragma once

#include <stdint.h>

#if defined(HW_PROTO)

// --- Laser rangefinder M01 (UART2) ---
static constexpr int PIN_LASER_RX  = 17;  // ESP32 RX <- laser TXD
static constexpr int PIN_LASER_TX  = 16;  // ESP32 TX -> laser RXD
static constexpr int PIN_LASER_ENA = 5;   // laser enable, HIGH = on
#define HAS_LASER_ENA 1

// --- Encoder HEDM-5500 (5 V outputs through resistor dividers) ---
// GPIO34/35 are input-only and have no internal pull-ups.
static constexpr int PIN_ENC_A = 34;
static constexpr int PIN_ENC_B = 35;

// --- I2C (Tic T825) ---
static constexpr int PIN_I2C_SDA = 21;
static constexpr int PIN_I2C_SCL = 22;

// --- Zero button (added 2026-12-07) ---
// Manual push button from GPIO32 to GND, no RC filter: the internal pull-up is
// used and contact bounce is handled in software (src/HomeSwitch.h).
static constexpr int PIN_HOME_SW = 32;
static constexpr bool HOME_SW_INTERNAL_PULLUP = true;
#define HAS_HOME_SW 1

#elif defined(HW_PCB)

// Pin map from the KiCad schematic (~/Workspace/pcb_laser/laser_pcb).
// Not tested on hardware yet.
static constexpr int PIN_LASER_RX  = 16;  // ESP32 RX2 <- laser TXD
static constexpr int PIN_LASER_TX  = 17;  // ESP32 TX2 -> laser RXD
#define HAS_LASER_ENA 0                   // no ENA line on the PCB

static constexpr int PIN_ENC_A = 35;
static constexpr int PIN_ENC_B = 34;

static constexpr int PIN_I2C_SDA = 21;    // shared with the OLED header
static constexpr int PIN_I2C_SCL = 22;

static constexpr int PIN_HOME_SW  = 32;   // D2F-01F home switch, RC-filtered
static constexpr bool HOME_SW_INTERNAL_PULLUP = false;  // external pull-up on the board
#define HAS_HOME_SW 1
static constexpr int PIN_LED_STAT = 4;

#else
#error "No hardware selected: build with -DHW_PROTO or -DHW_PCB (see platformio.ini)"
#endif

// The home/zero switch is active LOW on both boards (closed = GPIO pulled to GND).

// --- Common to all boards ---
static constexpr uint32_t SERIAL_BAUD   = 115200;  // USB serial monitor
static constexpr uint32_t LASER_BAUD    = 9600;    // M01 default
static constexpr uint8_t  LASER_ADDR    = 0x00;    // M01 default slave address (0x7F = broadcast)
static constexpr uint32_t I2C_CLOCK_HZ  = 400000;
static constexpr uint8_t  TIC_I2C_ADDR  = 0x0F;

// --- Mechanics ---
// Motor: Joy-IT NEMA08-05HS, 1.8 deg/step, direct drive.
// Microstep mode is configured in the Tic (Tic Control Center), not in code;
// keep this value in sync with the Tic settings.
static constexpr int32_t MOTOR_FULL_STEPS_PER_REV = 200;
static constexpr int32_t TIC_MICROSTEPS           = 8;
static constexpr int32_t MOTOR_USTEPS_PER_REV     = MOTOR_FULL_STEPS_PER_REV * TIC_MICROSTEPS;  // 1600
// The firmware reads the step mode from the Tic at startup and refuses to move
// if it does not match TIC_MICROSTEPS.

// Soft limits of the Tic position, in microsteps around position 0.
// Mechanical reason: the laser cable loop allows about one free turn, so 0 must
// be the shaft position with the cable in its neutral (centred) position.
// Range chosen 2026-12-06: one full revolution (1600) for E1/E2 plus a margin.
// This is a mechanical safety limit, not a calibration value.
static constexpr int32_t MOTOR_LIMIT_MIN = -850;
static constexpr int32_t MOTOR_LIMIT_MAX =  850;

// Tic command timeout: DISABLED on purpose in the Tic settings (Tic Control
// Center). The firmware therefore sends no keep-alive commands, and the motor
// keeps holding its position if the ESP32 resets or stops talking.

// --- Encoder HEDM-5500 B (datasheet: docs/vendor/hedm5500/README.md) ---
// Nominal code wheel resolution, option B. The counts/rev actually used for
// angles must still come from measurement (docs/CALIBRATION_PROCEDURE.md, E1).
static constexpr int32_t ENC_CPR = 1000;
// Shortest legitimate logic state: 90 deg_e - Delta_S max (45 deg_e, HEDM-5500
// two-channel, AV02-1046EN "Encoding Characteristics").
static constexpr int32_t ENC_MIN_STATE_DEG_E = 90 - 45;

// PCNT glitch filter, in APB clock cycles (ESP32: 80 MHz, max 1023 = 12.79 us).
// Pulses shorter than this are ignored, and every edge is delayed by it.
// Requirement: the filter must be shorter than the shortest legitimate state
// at the highest shaft speed:
//   t_filter < (ENC_MIN_STATE_DEG_E / 360) / (ENC_CPR * rev_per_s)
//   => rev_per_s_max = 45/360 / (1000 * 12.79 us) = 9.78 rev/s
//                    = 15640 ustep/s at MOTOR_USTEPS_PER_REV = 1600.
// The scanner moves far slower, so the longest possible filter is used: it
// rejects the most noise on the 5 V lines through resistor dividers.
// The firmware computes the limit from these constants and warns at boot if the
// Tic max_speed setting exceeds it (see encMaxUstepsPerSec() in src/App.h).
static constexpr uint16_t ENC_FILTER_APB_CYCLES = 1023;
