#ifndef BL0942_H
#define BL0942_H

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace Bl0942 {
const uint32_t baudRate = 9600;
const uint8_t readCommand = 0x58;
const uint8_t writeCommand = 0xA8;
const uint8_t fullPacket = 0xAA;
const uint8_t packetHeader = 0x55;
const size_t packetSize = 23;
const size_t writeSize = 6;
const uint8_t modeRegister = 0x19;
const uint8_t protectRegister = 0x1D;
const uint32_t defaultMode = 0x87;
const uint32_t unlock = 0x55;
const float currentReference = 251065.6814f;

inline float current(const uint8_t* packet) {
  uint8_t sum = readCommand;
  for (size_t i = 0; i < packetSize - 1; i++) {
    sum += packet[i];
  }
  if (packet[0] != packetHeader || packet[packetSize - 1] != (uint8_t)(sum ^ 0xFF)) return NAN;
  uint32_t raw = packet[1] | (uint32_t)packet[2] << 8 | (uint32_t)packet[3] << 16;
  return raw / currentReference;
}

inline void writePacket(uint8_t* packet, uint8_t reg, uint32_t value) {
  packet[0] = writeCommand;
  packet[1] = reg;
  packet[2] = value;
  packet[3] = value >> 8;
  packet[4] = value >> 16;
  uint8_t sum = 0;
  for (size_t i = 0; i < writeSize - 1; i++) {
    sum += packet[i];
  }
  packet[5] = sum ^ 0xFF;
}
}

#endif
