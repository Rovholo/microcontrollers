#ifndef DIMMER_H
#define DIMMER_H

#include "Board.h"

class Dimmer {
public:
  static const uint8_t minBrightness = 1;
  static const uint8_t maxBrightness = 100;
  static const int8_t notCalibrating = -1;
  static void begin(const Board& b);
  static bool isReady();
  static bool isUncalibrated();
  static void setBrightness(uint8_t percent);
  static uint8_t brightness();
  static bool startCalibration();
  static int8_t calibrationProgress();
  static const char* calibrationError();
  static bool takeTripped();
};

#endif
