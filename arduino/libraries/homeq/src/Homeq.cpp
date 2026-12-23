#include "Homeq.h"
#include "Persistence.h"
#include "Control.h"
#include "Mqtt.h"
#include "LocalMqtt.h"
#include "Http.h"
#include "Lan.h"
#include "BleSetup.h"
#include "SetupCipher.h"
#include "Thermal.h"
#include "Meter.h"
#include "Dimmer.h"
#include <ArduinoJson.h>
#include <Ticker.h>
#include <time.h>
#ifndef ESP8266
#include <esp_mac.h>
#endif

namespace {
const String action = "action";
const String status = "status";
const String mode = "mode";
const String operate = "operate";
const String toggle = "toggle";
const String on = "on";
const String off = "off";
const String closedStatus = "closed";
const String openStatus = "open";
const String idx = "index";
const String garageDoorType = "garage_door";
const String lightType = "light";
const String sensorType = "sensor";
const unsigned long offlineRestartTime = 24UL * 60 * 60 * 1000;
const unsigned long blinkTime = 5000;
const unsigned long retiredBlinkTime = 600;
const unsigned long inputStableTime = 2000;
const unsigned long inputSampleTime = 20;
const uint16_t inputStableSamples = inputStableTime / inputSampleTime;
const unsigned long switchStableTime = 50;
const uint32_t switchSampleTime = 10;
const uint8_t switchStableSamples = switchStableTime / switchSampleTime;
const unsigned long handoverTime = 5000;
const uint8_t recentIdCount = 8;
const unsigned long repeatTime = 10 * 1000;
const unsigned long remoteCauseTime = 60 * 1000;
const unsigned long resetAnnounceTime = 5000;
const unsigned long unsavedTime = 3 * 60 * 1000;
const time_t validTime = 1700000000;
const String causeKey = "cause";
const String brokerKey = "broker";
const String mqttKey = "mqtt";
const String timeKey = "ts";
const String remoteCause = "remote";
const String inputCause = "input";
const String overheatCause = "overheat";
const String overpowerCause = "overpower";
const String overheatedKey = "overheated";
const String homeAssistantKey = "homeAssistant";
const String homeAssistantEnabledKey = "homeAssistantEnabled";
const String switchModeKey = "switchMode";
const String toggleMode = "toggle";
const String followMode = "follow";
const String buttonMode = "button";
const char toggleCode = 'T';
const char followCode = 'F';
const char buttonCode = 'B';
const char unknownCode = 0;
const unsigned long dimHoldTime = 500;
const unsigned long dimStepTime = 40;
const String brightnessKey = "brightness";
const String successKey = "success";
const String calibrateAction = "calibrate";
const char* const uncalibratedKey = "uncalibrated";
const char* const calibrationKey = "calibration";
const char* const progressKey = "progress";
const char* const flagsKey = "flags";
const char* const errorsKey = "errors";
const String calibrationAborted = "cal_abort:";
const unsigned long brightnessReportTime = 700;
const unsigned long brightnessSaveTime = 5000;
const unsigned long garageCommandGuard = 15 * 1000;
const unsigned long memoryLogTime = 10UL * 60 * 1000;
const unsigned long mqttStuckTime = 10UL * 60 * 1000;
#ifdef ESP8266
const uint32_t lowBlock = 8 * 1024;
const uint32_t criticalBlock = 3 * 1024;
#else
const uint32_t lowBlock = 32 * 1024;
const uint32_t criticalBlock = 12 * 1024;
#endif

const Board* board = nullptr;
String boardId;
String* channelIds = nullptr;
DeviceType* channelTypes = nullptr;
uint8_t channelCount = 0;
bool legacyIds = false;
bool retired = false;
bool unsaved = false;
unsigned long unsavedTimer = 0;
unsigned long blinkTimer = 0;
unsigned long memoryTimer = 0;
String* prevStatuses;
String* stableStatuses;
uint16_t* levels;
unsigned long sampleTimer = 0;
String* causes;
unsigned long* remoteTimers;
time_t* changeTimes;
volatile bool* switchStates;
volatile uint8_t* switchCounts;
volatile bool* switchFlips;
volatile char* switchModes;
volatile bool wallButtonDown = false;
volatile bool wallButtonHeld = false;
volatile unsigned long wallButtonTimer = 0;
unsigned long dimTimer = 0;
bool dimsUp = true;
Ticker switchTicker;
String savedLights;
uint8_t seenBrightness = Dimmer::maxBrightness;
uint8_t reportedBrightness = Dimmer::maxBrightness;
uint8_t savedBrightness = Dimmer::maxBrightness;
unsigned long brightnessTimer = 0;
String recentIds[recentIdCount];
unsigned long recentIdTimers[recentIdCount];
uint8_t recentIdIndex = 0;

bool parseType(const String& value, DeviceType& type) {
  if (value == garageDoorType) {
    type = DeviceType::GARAGE_DOOR;
  } else if (value == lightType) {
    type = DeviceType::LIGHT;
  } else if (value == sensorType) {
    type = DeviceType::SENSOR;
  } else {
    return false;
  }
  return true;
}

bool isAllowedType(DeviceType type) {
  return board->dimmer == nullptr || type == DeviceType::LIGHT;
}

String typeName(DeviceType type) {
  switch (type) {
    case DeviceType::LIGHT: return lightType;
    case DeviceType::SENSOR: return sensorType;
    default: return garageDoorType;
  }
}

String readBoardId() {
#ifdef ESP8266
  String mac = WiFi.macAddress();
  mac.replace(":", "");
  mac.toLowerCase();
  return mac;
#else
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char id[13];
  snprintf(id, sizeof(id), "%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return String(id);
#endif
}

DeviceType storedType() {
  DeviceType type;
  return parseType(Persistence::get(Persistence::TYPE), type) ? type : board->defaultType;
}

void loadChannels() {
  String stored = Persistence::get(Persistence::CHANNELS);
  if (stored == "null") stored = "";
  uint8_t count = stored.isEmpty() ? 0 : 1;
  for (size_t i = 0; i < stored.length(); i++) {
    if (stored[i] == ',') count++;
  }
  if (count > board->channels) count = board->channels;
  legacyIds = count == 0;
  channelCount = legacyIds ? board->channels : count;
  channelIds = new String[channelCount];
  channelTypes = new DeviceType[channelCount];
  if (legacyIds) {
    DeviceType type = storedType();
    for (uint8_t i = 0; i < channelCount; i++) {
      channelIds[i] = Persistence::get(Persistence::ID);
      channelTypes[i] = type;
    }
    return;
  }
  int start = 0;
  for (uint8_t i = 0; i < channelCount; i++) {
    int end = stored.indexOf(',', start);
    if (end < 0) end = stored.length();
    String entry = stored.substring(start, end);
    start = end + 1;
    int split = entry.indexOf('|');
    channelIds[i] = split < 0 ? entry : entry.substring(0, split);
    if (split < 0 || !parseType(entry.substring(split + 1), channelTypes[i])) channelTypes[i] = board->defaultType;
  }
}

bool readChannels(JsonDocument& doc, String& stored, String& firstId) {
  JsonArray channels = doc[Persistence::CHANNELS].as<JsonArray>();
  if (channels.isNull()) {
    String id = doc["id"] | "";
    String type = doc[Persistence::TYPE] | "";
    DeviceType parsed;
    if (id.isEmpty() || (!type.isEmpty() && (!parseType(type, parsed) || !isAllowedType(parsed)))) return false;
    stored = id + "|" + (type.isEmpty() ? typeName(board->defaultType) : type);
    firstId = id;
    return true;
  }
  if (channels.size() == 0 || channels.size() > board->channels) return false;
  stored = "";
  for (JsonObject channel : channels) {
    String id = channel["id"] | "";
    String type = channel["type"] | "";
    DeviceType parsed;
    if (id.isEmpty() || id.indexOf(',') >= 0 || id.indexOf('|') >= 0 || !parseType(type, parsed) || !isAllowedType(parsed)) return false;
    if (stored.isEmpty()) firstId = id;
    if (!stored.isEmpty()) stored += ",";
    stored += id + "|" + type;
  }
  return true;
}

void handleCredential(JsonDocument& doc) {
  String secret = doc[Persistence::SECRET] | "";
  doc.remove(Persistence::SECRET);
  String channels;
  String firstId;
  if (!readChannels(doc, channels, firstId)) {
    Serial.println("handleCredential: unsupported channels");
    doc.clear();
    doc["success"] = false;
    doc["board"] = boardId;
    return;
  }
  Serial.printf("handleCredential: joining %s\n", doc[Persistence::WIFI_SSID].as<const char*>());
  bool connected = Lan::connectWifi(doc[Persistence::WIFI_SSID], doc[Persistence::WIFI_PASSWORD]);
  if (connected) {
    Persistence::set(Persistence::WIFI_SSID, doc[Persistence::WIFI_SSID]);
    Persistence::set(Persistence::WIFI_PASSWORD, doc[Persistence::WIFI_PASSWORD]);
    Persistence::set(Persistence::ID, firstId);
    Persistence::set(Persistence::HOME_ID, doc[Persistence::HOME_ID]);
    Persistence::set(Persistence::MQTT_BROKER, doc[Persistence::MQTT_BROKER]);
    Persistence::set(Persistence::MQTT_USER, doc[Persistence::MQTT_USER]);
    Persistence::set(Persistence::MQTT_PASSWORD, doc[Persistence::MQTT_PASSWORD]);
    Persistence::set(Persistence::SECRET, secret);
    Persistence::set(Persistence::CHANNELS, channels);
    if (doc[Persistence::UNDO_UNSAVED] | false) {
      Persistence::set(Persistence::UNDO_UNSAVED, String(true));
    } else {
      Persistence::remove(Persistence::UNDO_UNSAVED);
    }
    Persistence::set(Persistence::ACTIVE, String(true));
    Persistence::save();
  }
  doc.clear();
  doc["success"] = connected;
  doc["board"] = boardId;
}

String readStatus(const uint8_t& i) {
  if (channelTypes[i] == DeviceType::LIGHT) return Control::isRelayOn(i) ? on : off;
  return Control::isInputActive(i) ? closedStatus : openStatus;
}

String confirmedStatus(const uint8_t& i) {
  return channelTypes[i] == DeviceType::LIGHT ? readStatus(i) : stableStatuses[i];
}

bool isDimmable(const uint8_t& i) {
  return board->dimmer != nullptr && channelTypes[i] == DeviceType::LIGHT;
}

void addBrightness(JsonDocument& doc, const uint8_t& i) {
  if (isDimmable(i)) doc[brightnessKey] = Dimmer::brightness();
}

void addCalibration(JsonDocument& doc) {
  if (Dimmer::isUncalibrated()) doc.createNestedArray(flagsKey).add(uncalibratedKey);
  int8_t progress = Dimmer::calibrationProgress();
  if (progress != Dimmer::notCalibrating) doc.createNestedObject(calibrationKey)[progressKey] = progress;
  const char* error = Dimmer::calibrationError();
  if (error != nullptr) doc.createNestedArray(errorsKey).add(calibrationAborted + error);
}

time_t clockTime() {
  time_t now = time(nullptr);
  return now >= validTime ? now : 0;
}

void markRemote(const uint8_t& i) {
  causes[i] = remoteCause;
  remoteTimers[i] = millis();
}

String changeCause(const uint8_t& i) {
  if (channelTypes[i] == DeviceType::LIGHT) return causes[i];
  return causes[i] == remoteCause && millis() - remoteTimers[i] < remoteCauseTime ? remoteCause : inputCause;
}

bool isRepeat(const String& id) {
  if (id.isEmpty()) return false;
  for (uint8_t i = 0; i < recentIdCount; i++) {
    if (recentIds[i] == id && millis() - recentIdTimers[i] < repeatTime) return true;
  }
  recentIds[recentIdIndex] = id;
  recentIdTimers[recentIdIndex] = millis();
  recentIdIndex = (recentIdIndex + 1) % recentIdCount;
  return false;
}

void saveLights() {
  String states;
  for (uint8_t c = 0; c < channelCount; c++) {
    states += channelTypes[c] == DeviceType::LIGHT && Control::isRelayOn(c) ? '1' : '0';
  }
  if (states == savedLights) return;
  Persistence::saveLights(states);
  savedLights = states;
}

void setLight(const uint8_t& i, bool lightOn) {
  Control::relaySet(i, lightOn);
  saveLights();
}

void restoreLights() {
  savedLights = Persistence::getLights();
  for (uint8_t i = 0; i < channelCount && i < savedLights.length(); i++) {
    if (channelTypes[i] == DeviceType::LIGHT && savedLights[i] == '1') Control::relaySet(i, true);
  }
}

void restoreBrightness() {
  if (board->dimmer == nullptr) return;
  savedBrightness = Persistence::getBrightness(Dimmer::maxBrightness);
  seenBrightness = savedBrightness;
  reportedBrightness = savedBrightness;
  Dimmer::setBrightness(savedBrightness);
}

bool setBrightness(const uint8_t& i, JsonVariantConst value) {
  if (!isDimmable(i) || !value.is<float>() || !Dimmer::isReady() || Dimmer::isUncalibrated()) return false;
  Dimmer::setBrightness(constrain(lroundf(value.as<float>()), Dimmer::minBrightness, Dimmer::maxBrightness));
  if (!Control::isRelayOn(i)) markRemote(i);
  setLight(i, true);
  return true;
}

bool calibrate(const uint8_t& i) {
  if (!isDimmable(i) || !Dimmer::isReady()) return false;
  if (Dimmer::calibrationProgress() != Dimmer::notCalibrating) return true;
  if (Control::isRelayOn(i)) markRemote(i);
  setLight(i, false);
  return Dimmer::startCalibration();
}

void loadSwitchModes() {
  String stored = Persistence::get(Persistence::SWITCH_MODES);
  switchModes = new volatile char[channelCount];
  for (uint8_t i = 0; i < channelCount; i++) {
    char code = stored != "null" && i < stored.length() ? stored[i] : toggleCode;
    switchModes[i] = code == followCode || code == buttonCode ? code : toggleCode;
  }
}

char switchCode(const String& mode) {
  if (mode == toggleMode) return toggleCode;
  if (mode == followMode) return followCode;
  if (mode == buttonMode) return buttonCode;
  return unknownCode;
}

bool setSwitchMode(const uint8_t& i, const String& mode) {
  char code = switchCode(mode);
  if (code == unknownCode) return false;
  if (switchModes[i] == code) return true;
  switchModes[i] = code;
  String codes;
  for (uint8_t c = 0; c < channelCount; c++) {
    codes += (char)switchModes[c];
  }
  Persistence::persist(Persistence::SWITCH_MODES, codes);
  return true;
}

void keepSetup() {
  if (!unsaved) return;
  unsaved = false;
  Persistence::remove(Persistence::UNDO_UNSAVED);
  Persistence::save();
  Serial.println("saved in the app, keeping the setup");
}

void handleUnsaved() {
  if (!unsaved) return;
  if (!Mqtt::isConnected()) {
    unsavedTimer = millis();
    return;
  }
  if (millis() - unsavedTimer < unsavedTime) return;
  Serial.println("never saved in the app, undoing the setup");
  Mqtt::clearStates();
  Persistence::clearJson();
  Control::restart();
}

void runRequest(JsonDocument& doc, int16_t i) {
  Serial.printf("request for channel %d: ", i);
  serializeJson(doc, Serial);
  Serial.println("");
  String requested = doc[action] | "";
  String msgId = doc["id"] | "";
  bool success = !retired && i >= 0 && i < channelCount;
  if (success) {
    DeviceType type = channelTypes[i];
    bool turnsOn = requested == on || ((requested == toggle || requested == operate) && !Control::isRelayOn(i));
    if (Control::relaysBlocked() && (requested == operate || requested == on || requested == toggle ||
                                     requested == brightnessKey || requested == calibrateAction)) {
      success = false;
    } else if (isDimmable(i) && turnsOn && !Dimmer::isReady()) {
      success = false;
    } else if (requested == brightnessKey) {
      success = setBrightness(i, doc[brightnessKey]);
    } else if (requested == calibrateAction) {
      success = calibrate(i);
    } else if (requested == status) {
    } else if (type == DeviceType::GARAGE_DOOR && requested == operate) {
      if (!isRepeat(msgId) && Control::relayPulse(i)) markRemote(i);
    } else if (type == DeviceType::LIGHT && (requested == on || requested == off)) {
      if (Control::isRelayOn(i) != (requested == on)) markRemote(i);
      setLight(i, requested == on);
    } else if (type == DeviceType::LIGHT && (requested == toggle || requested == operate)) {
      if (!isRepeat(msgId)) {
        markRemote(i);
        setLight(i, !Control::isRelayOn(i));
      }
    } else {
      success = false;
    }
  }
  doc.clear();
  if (!msgId.isEmpty()) doc["id"] = msgId;
  doc["success"] = success;
  if (Control::relaysBlocked()) doc[overheatedKey] = true;
  if (success) {
    doc[status] = confirmedStatus(i);
    addBrightness(doc, i);
  } else if (requested == brightnessKey && Dimmer::isUncalibrated()) {
    doc[uncalibratedKey] = true;
  }
  if (success && requested == status) {
    doc[brokerKey] = Mqtt::brokerName();
    doc[mqttKey] = Mqtt::isConnected();
    doc[homeAssistantKey] = LocalMqtt::isConnected();
    doc[homeAssistantEnabledKey] = LocalMqtt::isAllowed();
    if (isDimmable(i)) addCalibration(doc);
  }
}

void handleLocalCommand(uint8_t i, const String& command) {
  StaticJsonDocument<256> doc;
  if (channelTypes[i] == DeviceType::GARAGE_DOOR) {
    String wanted = command == LocalMqtt::OPEN_COMMAND ? openStatus : command == LocalMqtt::CLOSE_COMMAND ? closedStatus : "";
    bool recent = remoteTimers[i] != 0 && millis() - remoteTimers[i] < garageCommandGuard;
    if (wanted.isEmpty() || stableStatuses[i] == wanted || recent) return;
    doc[action] = operate;
  } else {
    doc[action] = command;
  }
  runRequest(doc, i);
}

void handleLocalBrightness(uint8_t percent) {
  StaticJsonDocument<256> doc;
  doc[action] = brightnessKey;
  doc[brightnessKey] = percent;
  runRequest(doc, 0);
}

void handleMqttRequest(JsonDocument& doc, uint8_t i) {
  keepSetup();
  runRequest(doc, i);
}

int16_t requestedChannel(JsonDocument& doc) {
  int16_t channel = -1;
  if (legacyIds) {
    channel = doc[idx] | 0;
  } else {
    String device = doc["device"] | "";
    for (uint8_t i = 0; i < channelCount; i++) {
      if (channelIds[i] == device) channel = i;
    }
  }
  return channel;
}

void handleHttpRequest(JsonDocument& doc) {
  keepSetup();
  runRequest(doc, requestedChannel(doc));
}

bool handleSwitchMode(JsonDocument& doc) {
  int16_t i = requestedChannel(doc);
  if (retired || i < 0 || i >= channelCount || channelTypes[i] != DeviceType::LIGHT) return false;
  return setSwitchMode(i, doc[switchModeKey] | "");
}

bool changesLight(const uint8_t& i) {
  if (switchModes[i] != buttonCode) return true;
  if (!isDimmable(i)) return switchStates[i];
  if (switchStates[i]) {
    wallButtonTimer = millis();
    wallButtonHeld = false;
    wallButtonDown = true;
    return false;
  }
  bool pressed = wallButtonDown && !wallButtonHeld;
  wallButtonDown = false;
  return pressed;
}

void sampleSwitches() {
  if (retired) return;
  for (uint8_t i = 0; i < channelCount; i++) {
    if (channelTypes[i] != DeviceType::LIGHT) continue;
    if (Control::isInputActive(i) == switchStates[i]) {
      switchCounts[i] = 0;
      continue;
    }
    switchCounts[i] = switchCounts[i] + 1;
    if (switchCounts[i] < switchStableSamples) continue;
    switchStates[i] = !switchStates[i];
    switchCounts[i] = 0;
    if (!changesLight(i)) continue;
    Control::relaySet(i, switchModes[i] == followCode ? switchStates[i] : !Control::isRelayOn(i));
    switchFlips[i] = true;
  }
}

void handleSwitches() {
  bool flipped = false;
  for (uint8_t i = 0; i < channelCount; i++) {
    if (!switchFlips[i]) continue;
    switchFlips[i] = false;
    causes[i] = inputCause;
    flipped = true;
  }
  if (flipped) saveLights();
}

void handleHeldButton() {
  if (!wallButtonDown || switchModes[0] != buttonCode || !isDimmable(0) || !Control::isRelayOn(0)) return;
  if (!Dimmer::isReady() || Dimmer::isUncalibrated() || Dimmer::calibrationProgress() != Dimmer::notCalibrating) return;
  uint8_t level = Dimmer::brightness();
  if (!wallButtonHeld) {
    unsigned long pressedAt = wallButtonTimer;
    if (millis() - pressedAt < dimHoldTime) return;
    wallButtonHeld = true;
    dimsUp = level <= Dimmer::minBrightness || (level < Dimmer::maxBrightness && !dimsUp);
  }
  if (millis() - dimTimer < dimStepTime || level == (dimsUp ? Dimmer::maxBrightness : Dimmer::minBrightness)) return;
  dimTimer = millis();
  Dimmer::setBrightness(dimsUp ? level + 1 : level - 1);
}

void handleTemperature() {
  Thermal::poll();
  bool hot = Thermal::isOverheated();
  if (hot == Control::relaysBlocked()) return;
  Control::blockRelays(hot);
  if (!hot) {
    Serial.printf("board cooled to %.1f C, relays allowed again\n", Thermal::temperature());
    return;
  }
  Serial.printf("board overheated at %.1f C, switching relays off\n", Thermal::temperature());
  for (uint8_t i = 0; i < channelCount; i++) {
    if (!Control::isRelayOn(i)) continue;
    causes[i] = overheatCause;
    Control::relaySet(i, false);
  }
  saveLights();
}

void sampleInputs() {
  bool due = millis() - sampleTimer >= inputSampleTime;
  if (due) sampleTimer = millis();
  for (uint8_t i = 0; i < channelCount; i++) {
    bool light = channelTypes[i] == DeviceType::LIGHT;
    if (!light && !due) continue;
    String reading = readStatus(i);
    if (reading == stableStatuses[i]) {
      if (levels[i] > 0) levels[i]--;
      continue;
    }
    if (levels[i] == 0) changeTimes[i] = clockTime();
    if (light || ++levels[i] >= inputStableSamples) {
      stableStatuses[i] = reading;
      levels[i] = 0;
    }
  }
}

void handleOverload() {
  uint8_t tripped = Meter::takeTripped() | (Dimmer::takeTripped() ? 1 : 0);
  if (tripped == 0) return;
  for (uint8_t i = 0; i < channelCount; i++) {
    if (tripped & (1 << i)) causes[i] = overpowerCause;
  }
  saveLights();
}

void handleStatusChanges() {
  sampleInputs();
  handleOverload();
  for (uint8_t i = 0; i < channelCount; i++) {
    String current = stableStatuses[i];
    if (current == prevStatuses[i]) continue;
    StaticJsonDocument<256> doc;
    doc[status] = current;
    doc["prevStatus"] = prevStatuses[i];
    addBrightness(doc, i);
    doc[causeKey] = changeCause(i);
    if (changeTimes[i] > 0) doc[timeKey] = (unsigned long)changeTimes[i];
    if (Mqtt::sendState(doc, i)) {
      prevStatuses[i] = current;
    }
  }
}

void handleBrightness() {
  if (board->dimmer == nullptr) return;
  uint8_t current = Dimmer::brightness();
  if (current != seenBrightness) {
    seenBrightness = current;
    brightnessTimer = millis();
    return;
  }
  unsigned long steadyTime = millis() - brightnessTimer;
  if (current != savedBrightness && steadyTime >= brightnessSaveTime) {
    Persistence::saveBrightness(current);
    savedBrightness = current;
  }
  if (current == reportedBrightness || steadyTime < brightnessReportTime) return;
  StaticJsonDocument<256> doc;
  doc[successKey] = true;
  doc[status] = confirmedStatus(0);
  addBrightness(doc, 0);
  time_t now = clockTime();
  if (now > 0) doc[timeKey] = (unsigned long)now;
  if (Mqtt::sendState(doc, 0)) reportedBrightness = current;
}

void handleHomeAssistant() {
  if (Http::takeHomeAssistantChange()) LocalMqtt::configure();
  LocalMqtt::poll();
  for (uint8_t i = 0; i < channelCount; i++) {
    LocalMqtt::syncState(i, stableStatuses[i]);
  }
  if (board->dimmer != nullptr) LocalMqtt::syncBrightness(Dimmer::brightness());
  LocalMqtt::syncTemperature(Thermal::temperature(), Control::relaysBlocked());
}

void handleButton() {
  switch (Control::checkButton()) {
    case ButtonEvent::PRESS:
      Serial.println("reset button pressed");
      Control::restart();
      break;
    case ButtonEvent::HOLD:
      Serial.println("reset button held, clearing settings");
      if (Persistence::get(Persistence::ACTIVE).toInt() != 0 && Mqtt::announceReset(resetAnnounceTime)) {
        Serial.println("told HomeQ this device was reset");
      }
      Persistence::clearJson();
      Control::restart();
      break;
    default:
      break;
  }
}

uint32_t largestFreeBlock() {
#ifdef ESP8266
  return ESP.getMaxFreeBlockSize();
#else
  return ESP.getMaxAllocHeap();
#endif
}

void handleMemory() {
  uint32_t largest = largestFreeBlock();
  if (millis() - memoryTimer >= memoryLogTime) {
    memoryTimer = millis();
#ifdef ESP8266
    Serial.printf("memory: %u free, largest block %u, fragmentation %u%%\n", ESP.getFreeHeap(), largest,
                  ESP.getHeapFragmentation());
#else
    Serial.printf("memory: %u free, largest block %u\n", ESP.getFreeHeap(), largest);
#endif
  }
  bool stuck = WiFi.status() == WL_CONNECTED && Mqtt::offlineTime() >= mqttStuckTime && largest < lowBlock;
  if (largest >= criticalBlock && !stuck) return;
  Serial.printf("memory too broken up for TLS (largest block %u), restarting\n", largest);
  Control::restart();
}

void handleRecovery() {
  handleButton();
  if (millis() - blinkTimer >= (retired ? retiredBlinkTime : blinkTime)) {
    blinkTimer = millis();
    Control::ledBlink();
  }
  if (retired) return;
  handleMemory();
  Lan::poll();
  if (Lan::offlineTime() >= offlineRestartTime) {
    Serial.println("WiFi lost for too long");
    Control::restart();
  }
}

void onMqttConnect(bool firstConnect) {
  for (uint8_t i = 0; i < channelCount; i++) {
    StaticJsonDocument<256> doc;
    String current = confirmedStatus(i);
    doc[status] = current;
    if (firstConnect) prevStatuses[i] = current;
    doc[mode] = "connect";
    addBrightness(doc, i);
    time_t now = clockTime();
    if (now > 0) doc[timeKey] = (unsigned long)now;
    Mqtt::sendState(doc, i);
  }
}

void onRetire(const String& owner) {
  retired = true;
  for (uint8_t i = 0; i < Control::channelCount(); i++) {
    Control::relaySet(i, false);
  }
  Persistence::saveLights("");
  savedLights = "";
  Http::stopMdns();
  LocalMqtt::stop();
  Serial.printf("retired: board %s now runs this device. Hold reset for 5 seconds to set it up again\n", owner.c_str());
}

String hotspotName() {
  char name[16];
#ifdef ESP8266
  snprintf(name, sizeof(name), "homeQ-%06X", ESP.getChipId());
#else
  uint64_t mac = ESP.getEfuseMac();
  snprintf(name, sizeof(name), "homeQ-%06X", (uint32_t)((mac >> 24) & 0xFFFFFF));
#endif
  return String(name);
}

void provision() {
  SetupCipher::begin();
  StaticJsonDocument<256> about;
  about["channels"] = board->channels;
  about["board"] = boardId;
  about["key"] = SetupCipher::publicKey();
  about[Persistence::UNDO_UNSAVED] = true;
  String aboutJson;
  serializeJson(about, aboutJson);
  Http::setAbout(aboutJson);
  Lan::createHotspot(hotspotName(), "abcd1234", Lan::scanChannel());
  Http::init(handleCredential, false);
  BleSetup::begin(hotspotName(), aboutJson, handleCredential);
  while (Persistence::get(Persistence::ACTIVE).toInt() == 0) {
    Http::poll();
    BleSetup::poll();
    handleButton();
    delay(1);
  }
  unsigned long handoverTimer = millis();
  while (millis() - handoverTimer < handoverTime) {
    Http::poll();
    BleSetup::poll();
    delay(1);
  }
  BleSetup::end();
  SetupCipher::end();
  Lan::disconnectHotspot();
}
}

void Homeq::begin(const Board& b) {
  board = &b;
  Serial.begin(115200);
  Serial.println();
  Serial.println("init start");
  Persistence::init();
  Control::init(b);
  Thermal::init(b);
  Control::blockRelays(Thermal::isOverheated());
  Meter::begin(b);
  boardId = readBoardId();
  Serial.printf("board %s\n", boardId.c_str());

  if (Persistence::get(Persistence::ACTIVE).toInt() == 0) {
    Dimmer::begin(b);
    provision();
    Lan::stationOnly();
    loadChannels();
  } else {
    loadChannels();
    restoreBrightness();
    restoreLights();
    Dimmer::begin(b);
    Lan::stationOnly();
    Lan::connectWifi(Persistence::get(Persistence::WIFI_SSID), Persistence::get(Persistence::WIFI_PASSWORD));
  }
  for (uint8_t i = 0; i < channelCount; i++) {
    Serial.printf("channel %d: %s %s\n", i, channelIds[i].c_str(), typeName(channelTypes[i]).c_str());
  }
  Http::init(handleHttpRequest, true);
  Http::onSwitchMode(handleSwitchMode);

  prevStatuses = new String[channelCount];
  stableStatuses = new String[channelCount];
  levels = new uint16_t[channelCount];
  causes = new String[channelCount];
  remoteTimers = new unsigned long[channelCount];
  changeTimes = new time_t[channelCount];
  switchStates = new volatile bool[channelCount];
  switchCounts = new volatile uint8_t[channelCount];
  switchFlips = new volatile bool[channelCount];
  loadSwitchModes();
  for (uint8_t i = 0; i < channelCount; i++) {
    prevStatuses[i] = readStatus(i);
    stableStatuses[i] = prevStatuses[i];
    levels[i] = 0;
    causes[i] = inputCause;
    remoteTimers[i] = 0;
    changeTimes[i] = 0;
    switchStates[i] = Control::isInputActive(i);
    switchCounts[i] = 0;
    switchFlips[i] = false;
  }
  blinkTimer = millis();
  switchTicker.attach_ms(switchSampleTime, sampleSwitches);
  unsaved = Persistence::has(Persistence::UNDO_UNSAVED);
  unsavedTimer = millis();
  Mqtt::onOwned(keepSetup);
  Mqtt::init(handleMqttRequest, onMqttConnect, onRetire, channelIds, legacyIds ? 1 : channelCount, legacyIds, boardId);
  if (board->dimmer != nullptr) LocalMqtt::onBrightness(handleLocalBrightness);
  LocalMqtt::init(handleLocalCommand, boardId, channelTypes, channelCount, board->maxTemperature != 0);
  Serial.println("init done");
}

void Homeq::loop() {
  Http::poll();
  if (Http::restartRequested()) Control::restart();
  if (!retired) {
    handleTemperature();
    Mqtt::poll();
    handleSwitches();
    handleHeldButton();
    handleStatusChanges();
    handleBrightness();
    handleHomeAssistant();
    handleUnsaved();
  }
  handleRecovery();
}
