#include "LocalMqtt.h"
#include "Persistence.h"
#ifdef ESP8266
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>
#endif
#include <ArduinoJson.h>
#include <PubSubClient.h>

namespace {
const uint16_t defaultPort = 1883;
const uint16_t bufferSize = 768;
const uint16_t keepAliveSeconds = 30;
const uint16_t socketTimeoutSeconds = 3;
const unsigned long minRetryDelay = 5 * 1000;
const unsigned long maxRetryDelay = 60 * 1000;
const unsigned long temperatureTime = 60 * 1000;
const String idPrefix = "homeq_";
const String topicRoot = "homeq/";
const String discoveryPrefix = "homeassistant/";
const String configTopic = "/config";
const String availabilityTopic = "/availability";
const String stateTopic = "/state";
const String setTopic = "/set";
const String temperatureTopic = "/temperature";
const String overheatedTopic = "/overheated";
const String online = "online";
const String offline = "offline";
const String on = "on";
const String off = "off";
const String openState = "open";
const String closedState = "closed";
const String diagnostic = "diagnostic";
const String binarySensor = "binary_sensor";

WiFiClient netClient;
PubSubClient client(netClient);
LocalMqtt::CommandFunction commandCallback;
String boardId;
String base;
String host;
uint16_t port = defaultPort;
String user;
String password;
const DeviceType* channelTypes = nullptr;
uint8_t channelCount = 0;
bool temperatureSensor = false;
bool allowed = false;
bool enabled = false;
String* published = nullptr;
unsigned long retryTimer = 0;
unsigned long retryDelay = 0;
unsigned long temperatureTimer = 0;
bool temperatureSent = false;
bool overheatSent = false;
bool lastOverheated = false;

String channelTopic(uint8_t i, const String& kind) {
  return "~/" + String(i) + kind;
}

String channelName(uint8_t i) {
  String name;
  switch (channelTypes[i]) {
    case DeviceType::LIGHT: name = "Light"; break;
    case DeviceType::SENSOR: name = "Sensor"; break;
    default: name = "Garage door"; break;
  }
  return channelCount > 1 ? name + " " + String(i + 1) : name;
}

String component(DeviceType type) {
  switch (type) {
    case DeviceType::LIGHT: return "light";
    case DeviceType::SENSOR: return binarySensor;
    default: return "cover";
  }
}

bool publishConfig(const String& kind, const String& objectId, JsonDocument& doc) {
  doc["~"] = base;
  doc["uniq_id"] = idPrefix + boardId + "_" + objectId;
  doc["avty_t"] = "~" + availabilityTopic;
  JsonObject device = doc.createNestedObject("dev");
  device.createNestedArray("ids").add(idPrefix + boardId);
  device["name"] = "homeQ " + boardId.substring(boardId.length() > 6 ? boardId.length() - 6 : 0);
  device["mf"] = "homeQ";
  String payload;
  serializeJson(doc, payload);
  String topic = discoveryPrefix + kind + "/" + boardId + "_" + objectId + configTopic;
  return client.publish(topic.c_str(), payload.c_str(), true);
}

void publishChannelConfig(uint8_t i) {
  StaticJsonDocument<640> doc;
  doc["name"] = channelName(i);
  doc["stat_t"] = channelTopic(i, stateTopic);
  switch (channelTypes[i]) {
    case DeviceType::LIGHT:
      doc["cmd_t"] = channelTopic(i, setTopic);
      doc["pl_on"] = on;
      doc["pl_off"] = off;
      break;
    case DeviceType::SENSOR:
      doc["pl_on"] = openState;
      doc["pl_off"] = closedState;
      doc["dev_cla"] = "opening";
      break;
    default:
      doc["cmd_t"] = channelTopic(i, setTopic);
      doc["dev_cla"] = "garage";
      doc["pl_open"] = LocalMqtt::OPEN_COMMAND;
      doc["pl_cls"] = LocalMqtt::CLOSE_COMMAND;
      doc["pl_stop"] = (const char*)nullptr;
      doc["stat_open"] = openState;
      doc["stat_clsd"] = closedState;
      break;
  }
  publishConfig(component(channelTypes[i]), String(i), doc);
}

void publishTemperatureConfig() {
  StaticJsonDocument<640> temperature;
  temperature["name"] = "Temperature";
  temperature["stat_t"] = "~" + temperatureTopic;
  temperature["dev_cla"] = "temperature";
  temperature["unit_of_meas"] = "°C";
  temperature["stat_cla"] = "measurement";
  temperature["ent_cat"] = diagnostic;
  publishConfig("sensor", "temperature", temperature);
  StaticJsonDocument<640> overheated;
  overheated["name"] = "Overheated";
  overheated["stat_t"] = "~" + overheatedTopic;
  overheated["pl_on"] = on;
  overheated["pl_off"] = off;
  overheated["dev_cla"] = "problem";
  overheated["ent_cat"] = diagnostic;
  publishConfig(binarySensor, "overheated", overheated);
}

void receive(char* topic, byte* payload, unsigned int length) {
  String name(topic);
  String prefix = base + "/";
  if (!name.startsWith(prefix) || !name.endsWith(setTopic)) return;
  String index = name.substring(prefix.length(), name.length() - setTopic.length());
  if (index.isEmpty()) return;
  for (size_t k = 0; k < index.length(); k++) {
    if (!isDigit(index[k])) return;
  }
  long channel = index.toInt();
  if (channel >= channelCount) return;
  String command;
  command.reserve(length);
  for (unsigned int k = 0; k < length; k++) {
    command += (char)payload[k];
  }
  Serial.println("Home Assistant command for channel " + index + ": " + command);
  commandCallback((uint8_t)channel, command);
}

bool connect() {
  String clientId = idPrefix + boardId;
  String availability = base + availabilityTopic;
  const char* name = user.isEmpty() ? nullptr : user.c_str();
  const char* secret = user.isEmpty() ? nullptr : password.c_str();
  if (!client.connect(clientId.c_str(), name, secret, availability.c_str(), 1, true, offline.c_str())) return false;
  client.publish(availability.c_str(), online.c_str(), true);
  client.subscribe((base + "/+" + setTopic).c_str(), 1);
  for (uint8_t i = 0; i < channelCount; i++) {
    publishChannelConfig(i);
    published[i] = "";
  }
  if (temperatureSensor) publishTemperatureConfig();
  temperatureSent = false;
  overheatSent = false;
  return true;
}

void disconnect() {
  if (!client.connected()) return;
  client.publish((base + availabilityTopic).c_str(), offline.c_str(), true);
  client.disconnect();
}
}

void LocalMqtt::init(CommandFunction onCommand, const String& board, const DeviceType* types, uint8_t count, bool hasTemperature) {
  commandCallback = onCommand;
  boardId = board;
  base = topicRoot + board;
  channelTypes = types;
  channelCount = count;
  temperatureSensor = hasTemperature;
  published = new String[count];
  client.setBufferSize(bufferSize);
  client.setKeepAlive(keepAliveSeconds);
  client.setSocketTimeout(socketTimeoutSeconds);
  client.setCallback(receive);
  configure();
}

void LocalMqtt::configure() {
  disconnect();
  allowed = Persistence::get(Persistence::HA_ENABLED).toInt() != 0;
  enabled = allowed && Persistence::has(Persistence::HA_BROKER);
  host = enabled ? Persistence::get(Persistence::HA_BROKER) : "";
  long stored = Persistence::has(Persistence::HA_PORT) ? Persistence::get(Persistence::HA_PORT).toInt() : 0;
  port = stored > 0 && stored <= 65535 ? stored : defaultPort;
  user = Persistence::has(Persistence::HA_USER) ? Persistence::get(Persistence::HA_USER) : "";
  password = Persistence::has(Persistence::HA_PASSWORD) ? Persistence::get(Persistence::HA_PASSWORD) : "";
  retryDelay = 0;
  if (!allowed && Persistence::has(Persistence::HA_BROKER)) Serial.println("Home Assistant turned off");
  if (!enabled) return;
  client.setServer(host.c_str(), port);
  Serial.println("Home Assistant broker " + host + ":" + String(port));
}

void LocalMqtt::stop() {
  disconnect();
  allowed = false;
  enabled = false;
}

void LocalMqtt::poll() {
  if (!enabled || WiFi.status() != WL_CONNECTED) return;
  if (client.connected()) {
    client.loop();
    return;
  }
  if (retryDelay > 0 && millis() - retryTimer < retryDelay) return;
  retryTimer = millis();
  if (connect()) {
    retryDelay = 0;
    Serial.println("Home Assistant MQTT connected");
    return;
  }
  retryDelay = retryDelay == 0 ? minRetryDelay : min(retryDelay * 2, maxRetryDelay);
  Serial.println("Home Assistant MQTT failed, rc=" + String(client.state()) + ", retrying in " + String(retryDelay / 1000) + "s");
}

void LocalMqtt::syncState(uint8_t channel, const String& state) {
  if (channel >= channelCount || !client.connected() || published[channel] == state) return;
  String topic = base + "/" + String(channel) + stateTopic;
  if (client.publish(topic.c_str(), state.c_str(), true)) published[channel] = state;
}

void LocalMqtt::syncTemperature(float celsius, bool overheated) {
  if (!temperatureSensor || !client.connected()) return;
  if (!overheatSent || overheated != lastOverheated) {
    String topic = base + overheatedTopic;
    if (client.publish(topic.c_str(), (overheated ? on : off).c_str(), true)) {
      overheatSent = true;
      lastOverheated = overheated;
    }
  }
  if (isnan(celsius) || (temperatureSent && millis() - temperatureTimer < temperatureTime)) return;
  String topic = base + temperatureTopic;
  if (client.publish(topic.c_str(), String(celsius, 1).c_str(), true)) {
    temperatureSent = true;
    temperatureTimer = millis();
  }
}

bool LocalMqtt::isAllowed() {
  return allowed;
}

bool LocalMqtt::isConnected() {
  return enabled && client.connected();
}
