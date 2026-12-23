#include "Thermal.h"
#include <math.h>

namespace {
const unsigned long readInterval = 1000;
const uint8_t sampleCount = 8;
const float supplyMillivolts = 3300;
const float faultMillivolts = 50;
const uint32_t defaultSeriesOhms = 10000;
const float ntcOhms = 10000;
const float defaultBeta = 3350;
const float ntcKelvin = 298.15;
const float kelvinOffset = 273.15;
const float coolingMargin = 15;
const uint8_t hotReadingsToTrip = 3;
}

void Thermal::init(const Board& b) {
  board = &b;
  if (board->maxTemperature == 0) return;
#ifndef ESP8266
  analogSetPinAttenuation(board->temperaturePin, ADC_11db);
#endif
  for (uint8_t i = 0; i < hotReadingsToTrip; i++) {
    update();
  }
  readTimer = millis();
  Serial.printf("board temperature %.1f C, limit %u C\n", reading, board->maxTemperature);
}

float Thermal::readTemperature() {
#ifdef ESP8266
  return NAN;
#else
  uint32_t total = 0;
  for (uint8_t i = 0; i < sampleCount; i++) {
    total += analogReadMilliVolts(board->temperaturePin);
  }
  float millivolts = (float)total / sampleCount;
  if (millivolts <= faultMillivolts || millivolts >= supplyMillivolts - faultMillivolts) return NAN;
  float seriesOhms = board->temperatureSeriesOhms ? board->temperatureSeriesOhms : defaultSeriesOhms;
  float beta = board->temperatureBeta > 0 ? board->temperatureBeta : defaultBeta;
  float ohms = seriesOhms * millivolts / (supplyMillivolts - millivolts);
  return 1.0f / (1.0f / ntcKelvin + logf(ohms / ntcOhms) / beta) - kelvinOffset;
#endif
}

bool Thermal::poll() {
  if (board == nullptr || board->maxTemperature == 0 || millis() - readTimer < readInterval) return false;
  readTimer = millis();
  update();
  return true;
}

void Thermal::update() {
  reading = readTemperature();
  if (isnan(reading)) {
    hotReadings = 0;
    return;
  }
  if (reading >= board->maxTemperature) {
    if (hotReadings < hotReadingsToTrip) hotReadings++;
    if (hotReadings >= hotReadingsToTrip) overheated = true;
  } else {
    hotReadings = 0;
    if (reading <= board->maxTemperature - coolingMargin) overheated = false;
  }
}

float Thermal::temperature() {
  return reading;
}

bool Thermal::isOverheated() {
  return overheated;
}
