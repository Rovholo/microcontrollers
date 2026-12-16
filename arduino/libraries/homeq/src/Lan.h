#ifndef LAN_H
#define LAN_H

#include <Arduino.h>
#ifdef ESP8266
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>
#endif

class Lan {
private:
  inline static String ssid;
  inline static String password;
  inline static bool offline = false;
  inline static unsigned long offlineSince = 0;
  inline static unsigned long attemptTimer = 0;
  inline static uint16_t attempts = 0;
public:
  static bool connectWifi(const String& ssid, const String& password);
  static void poll();
  static unsigned long offlineTime();
  static uint8_t scanChannel();
  static void createHotspot(const String& ssid, const String& password, uint8_t channel);
  static void disconnectHotspot();
  static void stationOnly();
};

#endif
