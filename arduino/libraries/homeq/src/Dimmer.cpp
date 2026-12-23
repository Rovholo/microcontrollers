#include "Dimmer.h"

#ifdef ESP8266

void Dimmer::begin(const Board& b) {}

bool Dimmer::isReady() {
  return false;
}

bool Dimmer::isUncalibrated() {
  return false;
}

void Dimmer::setBrightness(uint8_t percent) {}

uint8_t Dimmer::brightness() {
  return maxBrightness;
}

bool Dimmer::startCalibration() {
  return false;
}

int8_t Dimmer::calibrationProgress() {
  return notCalibrating;
}

const char* Dimmer::calibrationError() {
  return nullptr;
}

bool Dimmer::takeTripped() {
  return false;
}

#else

#include "Control.h"
#include "DimmerProtocol.h"
#include "Overload.h"
#include <atomic>

namespace {
const uint8_t channel = 0;
const uint32_t tickTime = 50;
const uint32_t replyTimeout = 400;
const uint32_t stateInterval = 250;
const uint32_t powerInterval = 1000;
const uint32_t logInterval = 10 * 1000;
const uint32_t resendTime = 1000;
const uint32_t relinkTime = 1000;
const uint32_t resetTime = 10;
const uint32_t bootTime = 50;
const uint8_t missesToRelink = 3;
const uint8_t failuresToReset = 5;
const uint8_t faultReadings = 3;
const uint32_t taskStack = 4096;
const UBaseType_t taskPriority = 5;
const uint16_t levelsPerPercent = DimmerProtocol::maxLevel / Dimmer::maxBrightness;
const uint8_t startCalibrating = 1;
const uint32_t fadeOutTimeout = 10 * 1000;
const uint32_t settleTime = 1000;
const uint32_t calibrationStartTime = 6 * 1000;
const uint32_t calibrationPercentTime = 1400;
const uint32_t calibrationTimeout = 150 * 1000;
const int8_t lastPercent = 99;
const char* const interruptedError = "interrupted";
const char* const notStartedError = "not_started";
const char* const timeoutError = "timeout";
const char* const overheatError = "overtemp";
const char* const noLoadError = "no_load";
const char* const noSyncError = "no_synchro";
const char* const unsupportedLoadError = "unsupported_load";

enum class Calibration : uint8_t {
  IDLE,
  FADING,
  SETTLING,
  RUNNING,
};

const DimmerPins* pins = nullptr;
std::atomic<uint8_t> brightnessPercent{Dimmer::maxBrightness};
std::atomic<bool> ready{false};
std::atomic<bool> uncalibrated{false};
std::atomic<bool> tripped{false};
std::atomic<bool> calibrationWanted{false};
std::atomic<int8_t> progress{Dimmer::notCalibrating};
std::atomic<const char*> lastError{nullptr};

DimmerProtocol::Parser parser;
DimmerProtocol::State state = {};
Calibration calibration = Calibration::IDLE;
uint32_t calibrationTimer = 0;
bool calibrationSeen = false;
int32_t sentLevel = -1;
uint32_t sentTimer = 0;
uint8_t faults = 0;

bool exchange(uint8_t command, const uint8_t* payload, size_t length) {
  uint8_t frame[DimmerProtocol::maxFrame];
  while (Serial1.available()) Serial1.read();
  parser.reset();
  Serial1.write(frame, DimmerProtocol::writeFrame(frame, command, payload, length));
  uint32_t start = millis();
  while (millis() - start < replyTimeout) {
    while (Serial1.available()) {
      if (parser.add(Serial1.read()) && parser.command() == (command | DimmerProtocol::replyFlag)) return true;
    }
    vTaskDelay(1);
  }
  return false;
}

bool sayHello() {
  const uint8_t payload[] = {0};
  return exchange(DimmerProtocol::helloCommand, payload, sizeof(payload)) &&
         DimmerProtocol::isHello(parser.payload(), parser.length());
}

bool acceptState() {
  if (!DimmerProtocol::readState(parser.payload(), parser.length(), state)) return false;
  uncalibrated = (state.condition & DimmerProtocol::uncalibratedFlag) != 0;
  return true;
}

bool readState() {
  return exchange(DimmerProtocol::readCommand, nullptr, 0) && acceptState();
}

bool readPower(DimmerProtocol::Power& power) {
  const uint8_t payload[] = {0};
  return exchange(DimmerProtocol::powerCommand, payload, sizeof(payload)) &&
         DimmerProtocol::readPower(parser.payload(), parser.length(), power);
}

bool setLevel(uint16_t level) {
  bool faulty = (state.condition & ~DimmerProtocol::calibratingFlag) != 0;
  uint8_t payload[4];
  DimmerProtocol::writeWord(payload, level);
  DimmerProtocol::writeWord(payload + 2, DimmerProtocol::fadeTime(state.current, level));
  sentLevel = level;
  sentTimer = millis();
  faults = 0;
  uint8_t command = faulty && level > 0 ? DimmerProtocol::resetSetCommand : DimmerProtocol::setCommand;
  return exchange(command, payload, sizeof(payload)) && acceptState();
}

void resetChip() {
  Serial.println("dimming chip not answering, restarting it");
  digitalWrite(pins->boot, LOW);
  digitalWrite(pins->reset, LOW);
  vTaskDelay(pdMS_TO_TICKS(resetTime));
  digitalWrite(pins->reset, HIGH);
  vTaskDelay(pdMS_TO_TICKS(bootTime));
}

uint16_t wantedLevel() {
  if (!Control::isRelayOn(channel)) return 0;
  return uncalibrated ? DimmerProtocol::maxLevel : brightnessPercent * levelsPerPercent;
}

void switchOff(const char* reason) {
  tripped = true;
  faults = 0;
  Control::relaySet(channel, false);
  Serial.printf("%s, light switched off\n", reason);
}

void finishCalibration(const char* error) {
  calibration = Calibration::IDLE;
  lastError = error;
  progress = Dimmer::notCalibrating;
  sentLevel = -1;
  Serial.printf("calibration %s\n", error == nullptr ? "done" : error);
}

const char* calibrationProblem() {
  if (!calibrationSeen) return notStartedError;
  if (state.condition & DimmerProtocol::noLoadFlag) return noLoadError;
  if (state.condition & DimmerProtocol::noSyncFlag) return noSyncError;
  if (state.condition & DimmerProtocol::uncalibratedFlag) return unsupportedLoadError;
  return nullptr;
}

void sendCalibrate() {
  const uint8_t payload[] = {startCalibrating};
  bool started = exchange(DimmerProtocol::calibrateCommand, payload, sizeof(payload)) && parser.length() == 1 &&
                 parser.payload()[0] == DimmerProtocol::okStatus;
  if (!started) {
    finishCalibration(notStartedError);
    return;
  }
  calibration = Calibration::RUNNING;
  calibrationTimer = millis();
  calibrationSeen = false;
}

void beginCalibration() {
  if (calibration != Calibration::IDLE || !calibrationWanted.exchange(false)) return;
  Serial.println("calibration starting");
  calibration = Calibration::FADING;
  calibrationTimer = millis();
}

void runCalibration(bool fresh) {
  if (Control::relaysBlocked()) {
    finishCalibration(overheatError);
    return;
  }
  if (Control::isRelayOn(channel)) {
    finishCalibration(interruptedError);
    return;
  }
  uint32_t elapsed = millis() - calibrationTimer;
  switch (calibration) {
    case Calibration::FADING:
      if (fresh && state.requested == 0 && state.current == 0) {
        calibration = Calibration::SETTLING;
        calibrationTimer = millis();
      } else if (elapsed >= fadeOutTimeout) {
        finishCalibration(notStartedError);
      }
      break;
    case Calibration::SETTLING:
      if (elapsed >= settleTime) sendCalibrate();
      break;
    case Calibration::RUNNING: {
      if (elapsed >= calibrationTimeout) {
        finishCalibration(timeoutError);
        break;
      }
      progress = min<uint32_t>(elapsed / calibrationPercentTime, lastPercent);
      if (!fresh) break;
      bool busy = (state.condition & DimmerProtocol::calibratingFlag) != 0;
      if (busy) calibrationSeen = true;
      if (!busy && (calibrationSeen || elapsed >= calibrationStartTime)) finishCalibration(calibrationProblem());
      break;
    }
    default:
      break;
  }
}

void watchFaults() {
  if (!Control::isRelayOn(channel) || !(state.condition & DimmerProtocol::overcurrentFlag)) {
    faults = 0;
    return;
  }
  if (++faults >= faultReadings) switchOff("dimming chip reports too much current");
}

void updateLevel() {
  uint16_t level = wantedLevel();
  bool lost = state.requested != level && millis() - sentTimer >= resendTime;
  if (level != sentLevel || lost) setLevel(level);
}

void run(void*) {
  Overload overload(pins->maxWatts, pins->maxWatts);
  bool linked = false;
  uint8_t misses = 0;
  uint8_t failures = 0;
  uint32_t stateTimer = 0;
  uint32_t powerTimer = 0;
  uint32_t logTimer = millis() - logInterval;
  while (true) {
    vTaskDelay(pdMS_TO_TICKS(tickTime));
    beginCalibration();
    if (!linked) {
      if (calibration != Calibration::IDLE) runCalibration(false);
      linked = sayHello() && readState();
      if (!linked) {
        ready = false;
        if (++failures >= failuresToReset && calibration == Calibration::IDLE) {
          resetChip();
          failures = 0;
        }
        vTaskDelay(pdMS_TO_TICKS(relinkTime));
        continue;
      }
      Serial.printf("dimming chip ready, condition %02x, level %u\n", state.condition, state.current);
      failures = 0;
      misses = 0;
      sentLevel = state.requested;
      ready = true;
    }
    bool fresh = false;
    if (millis() - stateTimer >= stateInterval) {
      stateTimer = millis();
      fresh = readState();
      misses = fresh ? 0 : misses + 1;
      if (misses >= missesToRelink) {
        linked = false;
        ready = false;
        continue;
      }
      if (fresh && calibration == Calibration::IDLE) watchFaults();
    }
    if (calibration != Calibration::IDLE) runCalibration(fresh);
    if (calibration == Calibration::SETTLING || calibration == Calibration::RUNNING) continue;
    updateLevel();
    if (calibration != Calibration::IDLE || millis() - powerTimer < powerInterval) continue;
    powerTimer = millis();
    DimmerProtocol::Power power;
    if (!readPower(power)) continue;
    if (Control::isRelayOn(channel) && overload.add(&power.watts, 1)) switchOff("light uses too much power");
    if (millis() - logTimer >= logInterval) {
      logTimer = millis();
      Serial.printf("level %u, %.1f W, %.0f V, %.3f A\n", state.current, power.watts, power.volts, power.amps);
    }
  }
}
}

void Dimmer::begin(const Board& b) {
  pins = b.dimmer;
  if (pins == nullptr) return;
  digitalWrite(pins->reset, HIGH);
  pinMode(pins->reset, OUTPUT);
  digitalWrite(pins->reset, HIGH);
  digitalWrite(pins->boot, LOW);
  pinMode(pins->boot, OUTPUT);
  digitalWrite(pins->boot, LOW);
  Serial1.begin(DimmerProtocol::baudRate, SERIAL_8N1, pins->rx, pins->tx);
  if (xTaskCreate(run, "dimmer", taskStack, nullptr, taskPriority, nullptr) != pdPASS) {
    Serial.println("could not start the dimmer");
  }
}

bool Dimmer::isReady() {
  return ready;
}

bool Dimmer::isUncalibrated() {
  return uncalibrated;
}

void Dimmer::setBrightness(uint8_t percent) {
  brightnessPercent = constrain(percent, minBrightness, maxBrightness);
}

uint8_t Dimmer::brightness() {
  return brightnessPercent;
}

bool Dimmer::startCalibration() {
  if (!ready) return false;
  if (progress != notCalibrating) return true;
  lastError = nullptr;
  progress = 0;
  calibrationWanted = true;
  return true;
}

int8_t Dimmer::calibrationProgress() {
  return progress;
}

const char* Dimmer::calibrationError() {
  return lastError;
}

bool Dimmer::takeTripped() {
  return tripped.exchange(false);
}

#endif
