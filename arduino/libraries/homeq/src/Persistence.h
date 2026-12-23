#ifndef PERSISTENCE_H
#define PERSISTENCE_H

#include <Arduino.h>
#include <LittleFS.h>
#include <ArduinoJson.h>

class Persistence {
private:
#ifdef ESP8266
  inline static const String psFileName = "Persistence.json";
  inline static const String lightsFileName = "Lights.txt";
  inline static const String brightnessFileName = "Brightness.txt";
#else
  inline static const String psFileName = "/Persistence.json";
  inline static const String lightsFileName = "/Lights.txt";
  inline static const String brightnessFileName = "/Brightness.txt";
#endif
  inline static const String tempSuffix = ".tmp";
  static const uint8_t mountAttempts = 3;
  static const uint32_t retryDelay = 1000;
  static const uint32_t restartDelay = 5000;
  inline static DynamicJsonDocument settings{1536};
  static bool mount(bool format);
  static bool load(const String& name);
  static String read();
  static void write(const String& text);
public:
  inline static const String WIFI_SSID = "wifiSsid";
  inline static const String WIFI_PASSWORD = "wifiPassword";
  inline static const String ACTIVE = "active";
  inline static const String ID = "id";
  inline static const String HOME_ID = "homeId";
  inline static const String MQTT_BROKER = "mqttBrokerId";
  inline static const String MQTT_USER = "mqttUser";
  inline static const String MQTT_PASSWORD = "mqttPassword";
  inline static const String PENDING_BROKER = "pendingMqttBrokerId";
  inline static const String PENDING_USER = "pendingMqttUser";
  inline static const String PENDING_PASSWORD = "pendingMqttPassword";
  inline static const String SECRET = "secret";
  inline static const String TYPE = "type";
  inline static const String CHANNELS = "channels";
  inline static const String LIGHTS = "lights";
  inline static const String SWITCH_MODES = "switchModes";
  inline static const String UNDO_UNSAVED = "undoUnsaved";
  inline static const String HA_BROKER = "haBroker";
  inline static const String HA_PORT = "haPort";
  inline static const String HA_USER = "haUser";
  inline static const String HA_PASSWORD = "haPassword";
  inline static const String HA_ENABLED = "haEnabled";
  static String read(const String& name);
  static void write(const String& name, const String& text);
  static void init();
  static void clearJson();
  static String get(const String& key);
  static bool has(const String& key);
  static void remove(const String& key);
  static void set(const String& key, const String& value);
  static void save();
  static void persist(const String& key, const String& value);
  static String getLights();
  static void saveLights(const String& states);
  static uint8_t getBrightness(uint8_t fallback);
  static void saveBrightness(uint8_t percent);
};

#endif
