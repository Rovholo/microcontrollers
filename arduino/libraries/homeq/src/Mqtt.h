#ifndef MQTT_H
#define MQTT_H

#include "Persistence.h"
#include <Arduino.h>
#ifdef ESP8266
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>
#include <WiFiClientSecure.h>
#endif
#include <ArduinoJson.h>
#include <PubSubClient.h>

class Mqtt {
private:
  inline static String broker;
  inline static String username;
  inline static String password;
  inline static String clientId;
  inline static String home;
  inline static const String* channelIds = nullptr;
  inline static uint8_t channelCount = 0;
  inline static bool legacy = false;
  inline static String boardId;
  inline static bool connectedBefore = false;
  inline static bool ownerPending = false;
  inline static bool retired = false;
  inline static unsigned long ownerTimer = 0;
  inline static const unsigned long ownerWait = 2 * 1000;
  inline static const unsigned long minRetryDelay = 5 * 1000;
  inline static const unsigned long maxRetryDelay = 60 * 1000;
  inline static unsigned long retryTimer = 0;
  inline static unsigned long retryDelay = 0;
  inline static unsigned long connectedTimer = 0;
  inline static String* stateTopics = nullptr;
  inline static String* actionTopics = nullptr;
  inline static String* ownerTopics = nullptr;
  inline static String* reactionTopics = nullptr;
  inline static bool switching = false;
  inline static unsigned long switchStart = 0;
  inline static const unsigned long switchTime = 5 * 60 * 1000;
  static void handleConnection();
  static void finishConnect();
  static bool connect();
  static String topic(const String& kind, uint8_t index);
  static void buildTopics();
  static int16_t channelOf(const String* topics, const char* topic);
  static void keepNewBroker();
  static void dropNewBroker();
public:
#ifdef ESP8266
  static const size_t requestSize = 512;
#else
  static const size_t requestSize = 768;
#endif
  typedef void (*CallbackFunction)(JsonDocument& doc, uint8_t channel);
  typedef void (*ConnectFunction)(bool firstConnect);
  typedef void (*RetireFunction)(const String& owner);
  typedef void (*OwnedFunction)();
  static void init(CallbackFunction function, ConnectFunction onConnect, RetireFunction onRetire,
                   const String* ids, uint8_t count, bool legacyIds, const String& board);
  static void poll();
  static void handleMessage(const char* topic, JsonDocument& doc);
  static bool sendState(const JsonDocument& doc, uint8_t channel);
  static bool send(const char* topic, const JsonDocument& doc, bool retained = false);
  static unsigned long offlineTime();
  static bool isRetired();
  static bool isConnected();
  static String brokerName();
  static void onOwned(OwnedFunction function);
  static void clearStates();
  static bool announceReset(unsigned long waitTime);
};

#endif
