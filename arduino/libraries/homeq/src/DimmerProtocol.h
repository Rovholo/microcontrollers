#ifndef DIMMER_PROTOCOL_H
#define DIMMER_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

namespace DimmerProtocol {
const uint32_t baudRate = 57600;
const uint8_t firstHeader = 0xAA;
const uint8_t secondHeader = 0x55;
const uint8_t replyFlag = 0x80;
const uint8_t helloCommand = 0x30;
const uint8_t readCommand = 0x60;
const uint8_t setCommand = 0x61;
const uint8_t resetSetCommand = 0x62;
const uint8_t powerCommand = 0x66;
const uint8_t calibrateCommand = 0x67;
const uint8_t version = 11;
const uint8_t okStatus = 0x00;
const uint8_t faultStatus = 0x12;
const uint8_t overcurrentFlag = 0x02;
const uint8_t uncalibratedFlag = 0x08;
const uint8_t calibratingFlag = 0x10;
const uint8_t noSyncFlag = 0x20;
const uint8_t noLoadFlag = 0x40;
const uint16_t maxLevel = 1000;
const uint16_t fullFade = 30;
const size_t maxPayload = 10;
const size_t frameOverhead = 5;
const size_t maxFrame = maxPayload + frameOverhead;
const size_t stateSize = 7;
const size_t powerSize = 8;
const size_t helloSize = 3;

struct State {
  uint8_t condition;
  uint16_t requested;
  uint16_t current;
};

struct Power {
  float watts;
  float volts;
  float amps;
};

inline uint16_t readWord(const uint8_t* bytes) {
  return (uint16_t)(bytes[0] << 8 | bytes[1]);
}

inline void writeWord(uint8_t* bytes, uint16_t value) {
  bytes[0] = value >> 8;
  bytes[1] = value;
}

inline uint8_t checksum(const uint8_t* body, size_t length) {
  uint8_t sum = length - 1;
  for (size_t i = 0; i < length; i++) {
    sum += body[i];
  }
  return ~sum;
}

inline size_t writeFrame(uint8_t* frame, uint8_t command, const uint8_t* payload, size_t length) {
  frame[0] = firstHeader;
  frame[1] = secondHeader;
  frame[2] = length + 1;
  frame[3] = command;
  for (size_t i = 0; i < length; i++) {
    frame[4 + i] = payload[i];
  }
  frame[4 + length] = checksum(frame + 3, length + 1);
  return length + frameOverhead;
}

inline uint16_t fadeTime(uint16_t from, uint16_t to) {
  uint32_t change = from > to ? from - to : to - from;
  return change * fullFade / maxLevel;
}

inline bool isHello(const uint8_t* payload, size_t length) {
  return length == helloSize && payload[0] == okStatus && payload[1] == 0 && payload[2] == version;
}

inline bool readState(const uint8_t* payload, size_t length, State& state) {
  if (length != stateSize || (payload[0] != okStatus && payload[0] != faultStatus)) return false;
  state.condition = payload[2];
  state.requested = readWord(payload + 3);
  state.current = readWord(payload + 5);
  return true;
}

inline bool readPower(const uint8_t* payload, size_t length, Power& power) {
  if (length != powerSize || payload[0] != okStatus || payload[1] != 0) return false;
  power.watts = readWord(payload + 2) / 10.0f;
  power.volts = readWord(payload + 4);
  power.amps = readWord(payload + 6) / 1000.0f;
  return true;
}

class Parser {
private:
  uint8_t body[maxPayload + 1];
  uint8_t expected = 0;
  uint8_t received = 0;
  uint8_t step = 0;
public:
  void reset() {
    step = 0;
  }

  bool add(uint8_t value) {
    switch (step) {
      case 0:
        if (value == firstHeader) step = 1;
        return false;
      case 1:
        step = value == secondHeader ? 2 : value == firstHeader ? 1 : 0;
        return false;
      case 2:
        expected = value;
        received = 0;
        step = value > 0 && value <= sizeof(body) ? 3 : 0;
        return false;
      case 3:
        body[received++] = value;
        if (received == expected) step = 4;
        return false;
      default:
        step = 0;
        return value == checksum(body, expected);
    }
  }

  uint8_t command() const {
    return body[0];
  }

  const uint8_t* payload() const {
    return body + 1;
  }

  size_t length() const {
    return expected - 1;
  }
};
}

#endif
