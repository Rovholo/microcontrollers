#include "Lan.h"

namespace {
const unsigned long firstRetryTime = 60UL * 1000;
const unsigned long retryTime = 5UL * 60 * 1000;
}

bool Lan::connectWifi(const String& ssid, const String& password) {
  Serial.println("Wifi Connecting");
  Lan::ssid = ssid;
  Lan::password = password;
#ifdef ESP8266
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
#else
  WiFi.setSleep(false);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
#endif
  WiFi.begin(ssid, password);
  unsigned long prevTime = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - prevTime >= 10 * 1000) {
      Serial.println("\nWiFi not connected");
      if (WiFi.getMode() & WIFI_AP) WiFi.disconnect();
      return false;
    }
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected");
  return true;
}

void Lan::poll() {
  if (WiFi.status() == WL_CONNECTED) {
    if (offline) Serial.println("WiFi back after " + String(offlineTime() / 1000) + "s and " + String(attempts) + " retries");
    offline = false;
    return;
  }
  if (!offline) {
    offline = true;
    offlineSince = millis();
    attemptTimer = millis();
    attempts = 0;
    Serial.println("WiFi lost");
    return;
  }
  if (millis() - attemptTimer < (attempts == 0 ? firstRetryTime : retryTime)) return;
  attemptTimer = millis();
  attempts++;
  if (attempts == 1) {
    Serial.println("WiFi still down, reconnecting");
    WiFi.reconnect();
    return;
  }
  Serial.println("WiFi still down, rejoining " + ssid + " (retry " + String(attempts) + ")");
  WiFi.disconnect(false, false);
  WiFi.begin(ssid, password);
}

unsigned long Lan::offlineTime() {
  return offline ? millis() - offlineSince : 0;
}

uint8_t Lan::scanChannel() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  int16_t count = WiFi.scanNetworks();
  uint8_t channel = 1;
  int32_t strongest = INT32_MIN;
  for (int16_t i = 0; i < count; i++) {
    if (WiFi.RSSI(i) > strongest) {
      strongest = WiFi.RSSI(i);
      channel = WiFi.channel(i);
    }
  }
  Serial.println("Hotspot channel " + String(channel));
  return channel;
}

void Lan::createHotspot(const String& ssid, const String& password, uint8_t channel) {
  Serial.println("Creating hotspot...");
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(ssid, password, channel);
  Serial.println("Hotspot created");
}

void Lan::disconnectHotspot() {
  WiFi.softAPdisconnect(true);
  WiFi.scanDelete();
}

void Lan::stationOnly() {
  if (WiFi.getMode() & WIFI_AP) {
    Serial.println("Turning off a leftover hotspot");
    WiFi.softAPdisconnect(true);
  }
  WiFi.mode(WIFI_STA);
}
