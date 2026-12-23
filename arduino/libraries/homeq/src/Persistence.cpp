#include "Persistence.h"

bool Persistence::mount(bool format) {
  if (format) Serial.println("Last mount attempt, formatting if it fails");
#ifdef ESP8266
  LittleFSConfig config;
  config.setAutoFormat(false);
  LittleFS.setConfig(config);
  if (LittleFS.begin()) return true;
  return format && LittleFS.format() && LittleFS.begin();
#else
  return LittleFS.begin(format);
#endif
}

void Persistence::init() {
  uint8_t attempts = 0;
  while (!mount(attempts + 1 >= mountAttempts)) {
    Serial.println("Failed to mount file system");
    if (++attempts >= mountAttempts) {
      Serial.println("restarting...");
      delay(restartDelay);
      ESP.restart();
    }
    delay(retryDelay);
  }
  if (!load(psFileName) && !load(psFileName + tempSuffix)) {
    Serial.println("No readable settings, starting fresh");
    clearJson();
  }
  Serial.println("Persistence init");
}

bool Persistence::load(const String& name) {
  if (!LittleFS.exists(name)) return false;
  if (deserializeJson(settings, read(name)) || !settings.is<JsonObject>()) {
    Serial.printf("Unreadable settings in %s\n", name.c_str());
    settings.clear();
    return false;
  }
  return true;
}

String Persistence::read(const String& name) {
  File file = LittleFS.open(name, "r");
  if (!file) {
    Serial.printf("Failed to open file for reading: %s\n", name.c_str());
    return "";
  }
  String s = file.readString();
  file.close();
  return s;
}

void Persistence::write(const String& name, const String& text) {
  String temp = name + tempSuffix;
  File file = LittleFS.open(temp, "w");
  if (!file) {
    Serial.printf("Failed to open file for writing: %s\n", temp.c_str());
    return;
  }
  size_t written = file.println(text);
  file.close();
  if (written < text.length() || !LittleFS.rename(temp, name)) {
    Serial.printf("Failed to write file: %s\n", name.c_str());
  }
}

String Persistence::read() {
  return read(psFileName);
}

void Persistence::write(const String& text) {
  write(psFileName, text);
}

void Persistence::clearJson() {
  settings.clear();
  write("{}");
  LittleFS.remove(lightsFileName);
  if (LittleFS.exists(brightnessFileName)) LittleFS.remove(brightnessFileName);
}

String Persistence::get(const String& key) {
  return settings[key].as<String>();
}

void Persistence::remove(const String& key) {
  settings.remove(key);
}

bool Persistence::has(const String& key) {
  return !settings[key].isNull() && !settings[key].as<String>().isEmpty();
}

void Persistence::set(const String& key, const String& value) {
  settings[key] = value;
}

void Persistence::save() {
  String text;
  serializeJsonPretty(settings, text);
  write(text);
  deserializeJson(settings, text);
}

void Persistence::persist(const String& key, const String& value) {
  set(key, value);
  save();
}

String Persistence::getLights() {
  if (!LittleFS.exists(lightsFileName)) return has(LIGHTS) ? get(LIGHTS) : "";
  String states = read(lightsFileName);
  states.trim();
  return states;
}

void Persistence::saveLights(const String& states) {
  write(lightsFileName, states);
}

uint8_t Persistence::getBrightness(uint8_t fallback) {
  if (!LittleFS.exists(brightnessFileName)) return fallback;
  long percent = read(brightnessFileName).toInt();
  return percent > 0 && percent <= 100 ? percent : fallback;
}

void Persistence::saveBrightness(uint8_t percent) {
  write(brightnessFileName, String(percent));
}
