#include "Meter.h"

#ifdef ESP8266

void Meter::begin(const Board& b) {}

uint8_t Meter::takeTripped() {
  return 0;
}

#else

#include "Bl0942.h"
#include "Control.h"
#include "Overload.h"
#include <Wire.h>
#include <atomic>

namespace {
const uint32_t readInterval = 500;
const uint32_t startDelay = 200;
const uint32_t replyTimeout = 100;
const uint32_t logInterval = 10 * 1000;
const uint32_t taskStack = 4096;
const UBaseType_t taskPriority = 5;
const uint8_t maxMeterChannels = 2;
const uint32_t wireClock = 100000;
const uint16_t wireTimeout = 50;
const uint8_t adeAddress = 0x38;
const uint16_t adeConfig = 0x0102;
const uint16_t adeUnlocked = 0x0004;
const uint16_t adeUnlockRegister = 0x00FE;
const uint8_t adeUnlockValue = 0xAD;
const uint16_t adeTuningRegister = 0x0120;
const uint16_t adeTuningValue = 0x0030;
const uint16_t adeGainA = 0x0008;
const uint16_t adeGainB = 0x0009;
const uint16_t adeCurrentA = 0x031A;
const uint16_t adeCurrentB = 0x031B;
const float adeCurrentReference = 100000.0f;

const Board* board = nullptr;
std::atomic<uint8_t> tripped{0};

bool adeWrite(uint16_t reg, uint32_t value, uint8_t size) {
  Wire.beginTransmission(adeAddress);
  Wire.write((uint8_t)(reg >> 8));
  Wire.write((uint8_t)reg);
  for (uint8_t i = size; i > 0; i--) {
    Wire.write((uint8_t)(value >> (8 * (i - 1))));
  }
  return Wire.endTransmission() == 0;
}

float adeCurrent(uint16_t reg) {
  Wire.beginTransmission(adeAddress);
  Wire.write((uint8_t)(reg >> 8));
  Wire.write((uint8_t)reg);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(adeAddress, (uint8_t)4) != 4) return NAN;
  uint32_t raw = 0;
  for (uint8_t i = 0; i < 4; i++) {
    raw = raw << 8 | (uint8_t)Wire.read();
  }
  return raw / adeCurrentReference;
}

bool startAde7953() {
  return adeWrite(adeConfig, adeUnlocked, 2) && adeWrite(adeUnlockRegister, adeUnlockValue, 1) &&
         adeWrite(adeTuningRegister, adeTuningValue, 2) && adeWrite(adeGainA, 0, 1) && adeWrite(adeGainB, 0, 1);
}

void writeBl0942(uint8_t reg, uint32_t value) {
  uint8_t packet[Bl0942::writeSize];
  Bl0942::writePacket(packet, reg, value);
  Serial1.write(packet, sizeof(packet));
  Serial1.flush();
}

bool startBl0942() {
  writeBl0942(Bl0942::protectRegister, Bl0942::unlock);
  writeBl0942(Bl0942::modeRegister, Bl0942::defaultMode);
  writeBl0942(Bl0942::protectRegister, 0);
  return true;
}

float bl0942Current() {
  while (Serial1.available()) Serial1.read();
  Serial1.write(Bl0942::readCommand);
  Serial1.write(Bl0942::fullPacket);
  uint8_t packet[Bl0942::packetSize];
  if (Serial1.readBytes(packet, sizeof(packet)) != sizeof(packet)) return NAN;
  return Bl0942::current(packet);
}

bool startMeter() {
  return board->meter == MeterType::BL0942 ? startBl0942() : startAde7953();
}

uint8_t readMeter(float* amps) {
  if (board->meter == MeterType::BL0942) {
    amps[0] = bl0942Current();
    return 1;
  }
  amps[0] = adeCurrent(adeCurrentA);
  amps[1] = adeCurrent(adeCurrentB);
  return 2;
}

void switchOff() {
  uint8_t mask = 0;
  for (uint8_t i = 0; i < board->channels; i++) {
    if (Control::isRelayOn(i)) mask |= 1 << i;
  }
  tripped.fetch_or(mask);
  for (uint8_t i = 0; i < board->channels; i++) {
    Control::relaySet(i, false);
  }
}

void watch(void*) {
  Overload overload(board->maxCurrent, board->maxTotalCurrent);
  float amps[maxMeterChannels];
  bool started = false;
  uint32_t logTimer = millis() - logInterval;
  vTaskDelay(pdMS_TO_TICKS(startDelay));
  while (true) {
    if (!started) started = startMeter();
    uint8_t count = readMeter(amps);
    bool failed = false;
    float total = 0;
    for (uint8_t i = 0; i < count; i++) {
      if (isnan(amps[i])) failed = true;
      total += amps[i];
    }
    if (failed) started = false;
    if (overload.add(amps, count)) {
      switchOff();
      Serial.printf("overload at %.1f A, relays switched off\n", total);
    }
    if (millis() - logTimer >= logInterval) {
      logTimer = millis();
      if (failed) {
        Serial.println("power meter not answering, no overload protection");
      } else {
        Serial.printf("current %.2f A\n", total);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(readInterval));
  }
}
}

void Meter::begin(const Board& b) {
  board = &b;
  if (board->meter == MeterType::NONE) return;
  if (board->meter == MeterType::BL0942) {
    Serial1.begin(Bl0942::baudRate, SERIAL_8N1, board->meterRxSda, board->meterTxScl);
    Serial1.setTimeout(replyTimeout);
  } else {
    Wire.begin(board->meterRxSda, board->meterTxScl, wireClock);
    Wire.setTimeOut(wireTimeout);
  }
  if (xTaskCreate(watch, "meter", taskStack, nullptr, taskPriority, nullptr) != pdPASS) {
    Serial.println("could not start the power meter, no overload protection");
  }
}

uint8_t Meter::takeTripped() {
  return tripped.exchange(0);
}

#endif
