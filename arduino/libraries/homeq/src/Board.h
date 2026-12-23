#ifndef BOARD_H
#define BOARD_H

#include <Arduino.h>

enum class DeviceType : uint8_t {
  GARAGE_DOOR,
  LIGHT,
  SENSOR,
};

enum class MeterType : uint8_t {
  NONE,
  BL0942,
  ADE7953,
};

struct DimmerPins {
  uint8_t rx;
  uint8_t tx;
  uint8_t boot;
  uint8_t reset;
  uint8_t secondInput;
  float maxWatts;
};

struct Board {
  uint8_t led;
  int8_t button;
  uint8_t buttonMode;
  uint8_t buttonPressed;
  const uint8_t* relays;
  const uint8_t* inputs;
  uint8_t channels;
  uint8_t inputMode;
  uint8_t inputActive;
  DeviceType defaultType;
  uint8_t temperaturePin;
  uint8_t maxTemperature;
  MeterType meter;
  uint8_t meterRxSda;
  uint8_t meterTxScl;
  float maxCurrent;
  float maxTotalCurrent;
  uint32_t temperatureSeriesOhms;
  float temperatureBeta;
  const DimmerPins* dimmer;
};

#endif
