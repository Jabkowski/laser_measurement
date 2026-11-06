// =====Laser ranger M01 (6 pins) – Minimal Q/L/K/R =====
// SPDX-License-Identifier: MIT 
// Copyright (c) 2025 Andres Ros
// ESP32 Wemos Lolin32
// Laser ranging sensor 50m (Liancheng Electronics (Shenzhen) Co., Ltd. Store) AliExpress
// LOLIN32/ESP32: Module TX (yellow) -> RX ESP32 (GPIO33)
//                Module RX (green)  <- TX ESP32 (GPIO32)
//                ENA -> GPIO5 (high), MIN->3V3, GND->GND
// L=Turn Laser ON, Q= quick reading, K= Turn Laser OFF, R= reset module
// measurement in meters with two decimals

#include <Arduino.h>
#include "TicManager.h"
#include <ESP32Encoder.h>

// --- Pins (adjust if you use others) ---
static const int PIN_RX  = 17;   // Module TXD -> RX ESP32
static const int PIN_TX  = 16;   // Module RXD <- TX ESP32
static const int PIN_ENA = 5;    // ENA (HIGH = active)

// Encoder pins: use pins with internal pull-ups if you want to rely on internal resistors.
// GPIO34..39 are input-only and do NOT support internal pull-ups on many ESP32 modules,
// so prefer GPIO32/GPIO33 or provide external 10k pull-ups to 3.3V if you must use 34/35.
static const int ENC_PIN_A = 34; // change if needed
static const int ENC_PIN_B = 35; // change if needed

// --- UART ---
HardwareSerial LZR(2);

// --- Commands ---
const uint8_t CMD_LASER_ON[]  = {0xAA,0x00,0x01,0xBE,0x00,0x01,0x00,0x01,0xC1};
const uint8_t CMD_LASER_OFF[] = {0xAA,0x00,0x01,0xBE,0x00,0x01,0x00,0x00,0xC0};
const uint8_t CMD_QUICK[]     = {0xAA,0x00,0x00,0x22,0x00,0x01,0x00,0x00,0x23};
const uint8_t CMD_READ_RES[]  = {0xAA,0x80,0x00,0x22,0xA2};
const uint8_t CMD_CONTINUOUS[] = {0xAA,0x00,0x00,0x21,0x00,0x01,0x00,0x00,0x22}; // Continuous mode
// --- State ---
float lastMeters = NAN;
int loop_count = 0; // count up to max 360degree continuous rotation, then reset to 0 (enc ~4096 per rev)
long start_continuous = 0; // timestamp when continuous mode started, used to track timeouts
uint32_t prev_time_read_dist = 0;
// --- Encoder ---
ESP32Encoder encoder;

// --- Utilities ---
static inline void enaHigh(){ pinMode(PIN_ENA,OUTPUT); digitalWrite(PIN_ENA,HIGH); }
static inline void enaLow(){  pinMode(PIN_ENA,OUTPUT); digitalWrite(PIN_ENA,LOW);  }
static inline void powerCycle(){ enaLow(); delay(120); enaHigh(); delay(400); }

static inline bool csumOK(const uint8_t* f,int n){
  if(n<3) return false; uint32_t s=0; for(int i=1;i<n-1;i++) s+=f[i]; return ((uint8_t)s)==f[n-1];
}
static inline uint32_t bcd32(const uint8_t* b){
  uint32_t v=0; for(int i=0;i<4;i++){ v=v*100 + ((b[i]>>4)&0x0F)*10 + (b[i]&0x0F); } return v;
}

// Reads for 'ms' milliseconds and, if it finds a valid frame (13B), prints meters and returns true
bool readMeters(unsigned long ms){
   Serial.print("started readMeters: "); Serial.print(millis());
  uint8_t f[16]; int pos=0; unsigned long t0=millis(), last=0; bool any=false;
  while(millis()-t0 < ms){
    Serial.print("while millis()"); Serial.println(millis());
    while(LZR.available()){
      uint8_t x=LZR.read();
      Serial.print("x=0x"); Serial.print(x, HEX); Serial.print(" ");
      if(pos==0 && x!=0xAA) continue;
      f[pos++]=x; last=millis();
      if(pos==13){
        if(f[0]==0xAA && f[4]==0x00 && f[5]==0x04 && csumOK(f,13)){
          uint8_t func=f[3];
          if(func==0x20 || func==0x21 || func==0x22){
            lastMeters = bcd32(&f[6]) / 1000.0f;
            Serial.print(lastMeters, 3);
            any = true;
          }
        }
        pos=0;
      }
      if(pos>=13) pos=0;
    }
    if(pos>0 && last && millis()-last>80){ pos=0; last=0; }
  }
  return any;
}

// --- Actions ---
void doLaserOn(){  LZR.write(CMD_LASER_ON,  sizeof(CMD_LASER_ON));  LZR.flush(); }
void doLaserOff(){ LZR.write(CMD_LASER_OFF, sizeof(CMD_LASER_OFF)); LZR.flush(); }

void doQuick(){
  while(LZR.available()) LZR.read();           // clear RX
  LZR.write(CMD_QUICK, sizeof(CMD_QUICK)); LZR.flush();
  if(!readMeters(1000)){                       // wait for frame
    LZR.write(CMD_READ_RES, sizeof(CMD_READ_RES)); LZR.flush(); // try last result
    readMeters(200);
  }
}

void doContinuous(TicManager& ticManager){
  while(LZR.available()) LZR.read();           // clear RX
  LZR.write(CMD_CONTINUOUS, sizeof(CMD_CONTINUOUS)); LZR.flush();
  Serial.println("CONTINUOUS MODE STARTED");
  ticManager.requestMove(REQUEST_CONTINUOUS, 1);
  start_continuous = millis();
}

void doReset(){                                // R = "clear/reset"
  powerCycle();                                 // only resets the module
  while(LZR.available()) LZR.read();            // clear RX
  lastMeters = NAN;
  Serial.println("OK RESET");
}

TicManager ticManager(0x0F); // Replace 0x0F with your Tic I2C address if different

// --- Setup / Loop ---
void setup(){
  Serial.begin(115200);
  enaHigh();
  LZR.begin(9600, SERIAL_8N1, PIN_RX, PIN_TX);
  LZR.setTimeout(500);
  // Initialize encoder (A/B) with full quadrature decoding for highest precision
  // Ensure inputs have defined level: enable internal pull-ups on pins that support them
  pinMode(ENC_PIN_A, INPUT_PULLUP);
  pinMode(ENC_PIN_B, INPUT_PULLUP);
  encoder.attachFullQuad(ENC_PIN_A, ENC_PIN_B);
  encoder.setCount(0);

  ticManager.begin();
  ticManager.setLimits(-50,2200); // example limits

  Serial.println("\nM01 ready: Q=measure  L=laser ON  K=laser OFF  R=reset  C=continuous");
}

void loop(){
  ticManager.Run();
  if(Serial.available()){
    char c = toupper((unsigned char)Serial.read());
    if(c=='Q') doQuick();
    else if(c=='L') doLaserOn();
    else if(c=='K') doLaserOff();
    else if(c=='R') doReset();
    else if(c=='C') doContinuous(ticManager);
    else if(c=='W') ticManager.requestMove(REQUEST_MOVE, -100); // example: move 1000 steps backward
    else if(c=='S') ticManager.endContinuous();
    else if(c=='D') ticManager.doStep(); // step in continuous mode
  }
  // in case frames arrive (e.g., continuous mode activated externally)
  if(LZR.available()) {
    bool is_measured = readMeters(10);
    long newPos = encoder.getCount();
    Serial.print(" Enc: ");
    Serial.print(newPos);
    uint32_t now = millis();
    Serial.printf(" dt=%lu ms\n", now - prev_time_read_dist);
    prev_time_read_dist = now;
    // if(is_measured) {
    ticManager.doStep();
    loop_count++;
    // }
  }
  long diff_prev = millis() - prev_time_read_dist;
  if(diff_prev >= 3500 && ticManager.isContinuous() && loop_count >= 10) {
    // If we haven't received any frames for a while, but we are in continuous mode and have done some steps, it may be that the module finished continuous mode.
    loop_count = 0;
    Serial.print("Continuous mode timeout detected, dt=");
    Serial.println(millis() - start_continuous);
    LZR.write(CMD_CONTINUOUS, sizeof(CMD_CONTINUOUS)); LZR.flush();
    start_continuous = millis();
  }
  // --- Encoder position readout ---
  // static long lastPos = 0; // remember previous value to print only on change
  // long newPos = encoder.getCount();
  // if (newPos != lastPos) {
  //   Serial.print(" Enc: ");
  //   Serial.println(newPos);
  //   lastPos = newPos;
  // }
  delay(25); // small delay to avoid flooding the serial output
}
