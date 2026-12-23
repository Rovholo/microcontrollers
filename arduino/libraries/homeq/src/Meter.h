#ifndef METER_H
#define METER_H

#include "Board.h"

class Meter {
public:
  static void begin(const Board& b);
  static uint8_t takeTripped();
};

#endif
