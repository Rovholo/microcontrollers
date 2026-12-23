#ifndef LOCAL_MQTT_H
#define LOCAL_MQTT_H

#include "Board.h"
#include <Arduino.h>

class LocalMqtt {
public:
  inline static const String OPEN_COMMAND = "open";
  inline static const String CLOSE_COMMAND = "close";
  typedef void (*CommandFunction)(uint8_t channel, const String& command);
  typedef void (*BrightnessFunction)(uint8_t percent);
  static void init(CommandFunction onCommand, const String& board, const DeviceType* types, uint8_t count, bool hasTemperature);
  static void configure();
  static void stop();
  static void poll();
  static void onBrightness(BrightnessFunction function);
  static void syncBrightness(uint8_t percent);
  static void syncState(uint8_t channel, const String& state);
  static void syncTemperature(float celsius, bool overheated);
  static bool isConnected();
  static bool isAllowed();
};

#endif
