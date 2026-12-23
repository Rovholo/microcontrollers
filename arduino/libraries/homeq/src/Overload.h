#ifndef OVERLOAD_H
#define OVERLOAD_H

#include <math.h>
#include <stdint.h>

class Overload {
private:
  static const uint8_t readingsToTrip = 3;
  float maxChannel;
  float maxTotal;
  uint8_t highReadings = 0;
public:
  Overload(float channelLimit, float totalLimit) : maxChannel(channelLimit), maxTotal(totalLimit) {}

  bool add(const float* amps, uint8_t count) {
    float total = 0;
    bool high = false;
    for (uint8_t i = 0; i < count; i++) {
      if (isnan(amps[i])) {
        highReadings = 0;
        return false;
      }
      total += amps[i];
      if (amps[i] > maxChannel) high = true;
    }
    if (total > maxTotal) high = true;
    if (!high) {
      highReadings = 0;
      return false;
    }
    if (++highReadings < readingsToTrip) return false;
    highReadings = 0;
    return true;
  }
};

#endif
