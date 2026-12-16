#ifndef THERMAL_H
#define THERMAL_H

#include "Board.h"

class Thermal {
private:
  inline static const Board* board = nullptr;
  inline static float reading = NAN;
  inline static bool overheated = false;
  inline static uint8_t hotReadings = 0;
  inline static unsigned long readTimer = 0;
  static float readTemperature();
  static void update();
public:
  static void init(const Board& b);
  static bool poll();
  static float temperature();
  static bool isOverheated();
};

#endif
