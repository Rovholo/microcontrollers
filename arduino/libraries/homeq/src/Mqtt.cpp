#include "Mqtt.h"
#include "Certs.h"
#include <time.h>

namespace {
const time_t validTime = 1700000000;
const uint16_t keepAliveSeconds = 10;
const uint16_t brokerPort = 8883;
const size_t maxPayload = 512;
const char* const unreadBoardId = "000000000000";
const uint16_t packetSize = maxPayload + 128;
const uint32_t disconnectWait = 250;
#ifdef ESP8266
const uint16_t tlsBufferSize = 1024;
bool tlsSized = false;
#endif

Mqtt::CallbackFunction mqttCallback;
Mqtt::ConnectFunction connectCallback;
Mqtt::RetireFunction retireCallback;
Mqtt::OwnedFunction ownedCallback = nullptr;
WiFiClientSecure secureClient;
#ifdef ESP8266
BearSSL::Session tlsSession;
BearSSL::X509List trustAnchors;
#else
const String trustAnchors = String(ISRG_ROOT_YR) + ISRG_ROOT_X1;
#endif
PubSubClient client(secureClient);

void receive(char* topic, byte* payload, unsigned int length) {
  if (length == 0) return;
  StaticJsonDocument<Mqtt::requestSize> doc;
  DeserializationError error = deserializeJson(doc, payload, length);
  if (error) {
    Serial.print("json deserialize failed: ");
    Serial.println(error.c_str());
    return;
  }
  Mqtt::handleMessage(topic, doc);
}

int lastSslError(char* text, size_t length) {
#ifdef ESP8266
  return secureClient.getLastSSLError(text, length);
#else
  return secureClient.lastError(text, length);
#endif
}

void clearPendingBroker() {
  Persistence::remove(Persistence::PENDING_BROKER);
  Persistence::remove(Persistence::PENDING_USER);
  Persistence::remove(Persistence::PENDING_PASSWORD);
}

bool lookup(const String& host, IPAddress& ip) {
#ifdef ESP8266
  return WiFi.hostByName(host.c_str(), ip, 2000);
#else
  return WiFi.hostByName(host.c_str(), ip);
#endif
}
}

String Mqtt::topic(const String& kind, uint8_t index) {
  uint8_t i = legacy || index >= channelCount ? 0 : index;
  return home + "/" + kind + "/" + channelIds[i];
}

void Mqtt::buildTopics() {
  stateTopics = new String[channelCount];
  actionTopics = new String[channelCount];
  ownerTopics = new String[channelCount];
  reactionTopics = new String[channelCount];
  for (uint8_t i = 0; i < channelCount; i++) {
    stateTopics[i] = topic("state", i);
    actionTopics[i] = topic("action", i);
    ownerTopics[i] = topic("owner", i);
    reactionTopics[i] = topic("reaction", i);
  }
}

int16_t Mqtt::channelOf(const String* topics, const char* topic) {
  for (uint8_t i = 0; i < channelCount; i++) {
    if (strcmp(topics[i].c_str(), topic) == 0) return i;
  }
  return -1;
}

void Mqtt::handleConnection() {
  if (retired || isConnected() || WiFi.status() != WL_CONNECTED) return;
  time_t now = time(nullptr);
  if (now < validTime) return;
  if (retryDelay > 0 && millis() - retryTimer < retryDelay) return;
  retryTimer = millis();
#ifdef ESP8266
  secureClient.setX509Time(now);
#endif
  IPAddress brokerIp;
  bool reachable = lookup(broker, brokerIp);
#ifdef ESP8266
  if (reachable && !tlsSized) {
    tlsSized = true;
    if (BearSSL::WiFiClientSecure::probeMaxFragmentLength(brokerIp, brokerPort, tlsBufferSize)) {
      secureClient.setBufferSizes(tlsBufferSize, tlsBufferSize);
      Serial.printf("TLS buffers set to %u\n", tlsBufferSize);
    }
  }
#endif
  if (reachable && connect()) {
    Serial.println("MQTT connected, checking owner");
    if (switching) keepNewBroker();
    retryDelay = 0;
    for (uint8_t i = 0; i < channelCount; i++) {
      client.subscribe(ownerTopics[i].c_str(), 1);
    }
    ownerPending = true;
    ownerTimer = millis();
  } else {
    retryDelay = retryDelay == 0 ? minRetryDelay : min(retryDelay * 2, maxRetryDelay);
    char sslError[64] = "";
    int sslCode = lastSslError(sslError, sizeof(sslError));
    Serial.printf("MQTT connection failed, rc=%d, ssl=%d %s, retrying in %lus\n", client.state(), sslCode, sslError,
                  retryDelay / 1000);
  }
}

void Mqtt::finishConnect() {
  ownerPending = false;
  for (uint8_t i = 0; i < channelCount; i++) {
    client.subscribe(actionTopics[i].c_str(), 1);
  }
  Serial.println("MQTT ready");
  connectCallback(!connectedBefore);
  connectedBefore = true;
}

void Mqtt::init(CallbackFunction function, ConnectFunction onConnect, RetireFunction onRetire,
                const String* ids, uint8_t count, bool legacyIds, const String& board) {
  switching = Persistence::has(Persistence::PENDING_BROKER);
  broker = Persistence::get(switching ? Persistence::PENDING_BROKER : Persistence::MQTT_BROKER);
  username = Persistence::get(switching ? Persistence::PENDING_USER : Persistence::MQTT_USER);
  password = Persistence::get(switching ? Persistence::PENDING_PASSWORD : Persistence::MQTT_PASSWORD);
  switchStart = millis();
  if (switching) Serial.printf("trying new broker %s\n", broker.c_str());
  home = "home/" + Persistence::get(Persistence::HOME_ID);
  channelIds = ids;
  channelCount = count;
  legacy = legacyIds;
  boardId = board;
  clientId = board;
  buildTopics();
  connectedTimer = millis();

  configTime(0, 0, "pool.ntp.org", "time.google.com");
#ifdef ESP8266
  trustAnchors.append(ISRG_ROOT_YR);
  trustAnchors.append(ISRG_ROOT_X1);
  secureClient.setTrustAnchors(&trustAnchors);
  secureClient.setSession(&tlsSession);
  WiFiClient::setDefaultNoDelay(true);
#else
  secureClient.setCACert(trustAnchors.c_str());
#endif
  client.setServer(broker.c_str(), brokerPort);
  client.setBufferSize(packetSize);
  client.setSocketTimeout(5);
  client.setKeepAlive(keepAliveSeconds);
  mqttCallback = function;
  connectCallback = onConnect;
  retireCallback = onRetire;
  client.setCallback(receive);
  handleConnection();
}

bool Mqtt::connect() {
  Serial.println("Connecting MQTT");
  if (!client.connect(clientId.c_str(), username.c_str(), password.c_str(), stateTopics[0].c_str(), 1, true, "{\"status\":\"offline\"}")) return false;
#ifndef ESP8266
  secureClient.setNoDelay(true);
#endif
  return true;
}

bool Mqtt::isConnected() {
  return client.connected();
}

bool Mqtt::isRetired() {
  return retired;
}

bool Mqtt::announceReset(unsigned long waitTime) {
  if (retired || broker.isEmpty()) return false;
  unsigned long start = millis();
  while (!isConnected() && millis() - start < waitTime) {
    handleConnection();
    delay(10);
  }
  while (isConnected() && ownerPending && !retired && millis() - ownerTimer < ownerWait) {
    client.loop();
    delay(10);
  }
  if (retired || !isConnected()) return false;
  time_t now = time(nullptr);
  bool sent = true;
  for (uint8_t i = 0; i < channelCount; i++) {
    StaticJsonDocument<128> doc;
    doc["status"] = "offline";
    doc["mode"] = "reset";
    if (now >= validTime) doc["ts"] = (unsigned long)now;
    sent = sendState(doc, i) && sent;
  }
  client.loop();
  client.disconnect();
  delay(disconnectWait);
  return sent;
}

void Mqtt::onOwned(OwnedFunction function) {
  ownedCallback = function;
}

void Mqtt::clearStates() {
  if (retired || !isConnected()) return;
  for (uint8_t i = 0; i < channelCount; i++) {
    client.publish(stateTopics[i].c_str(), (const uint8_t*)nullptr, 0, true);
  }
  client.loop();
  client.disconnect();
  delay(disconnectWait);
}

void Mqtt::keepNewBroker() {
  switching = false;
  Persistence::set(Persistence::MQTT_BROKER, broker);
  Persistence::set(Persistence::MQTT_USER, username);
  Persistence::set(Persistence::MQTT_PASSWORD, password);
  clearPendingBroker();
  Persistence::save();
  Serial.println("new broker kept");
}

void Mqtt::dropNewBroker() {
  clearPendingBroker();
  Persistence::save();
  Serial.println("new broker never connected, going back to the old one");
  delay(500);
  ESP.restart();
}

String Mqtt::brokerName() {
  return broker;
}

void Mqtt::poll() {
  if (switching && !isConnected() && millis() - switchStart >= switchTime) dropNewBroker();
  handleConnection();
  if (!isConnected()) return;
  connectedTimer = millis();
  client.loop();
  if (ownerPending && !retired && millis() - ownerTimer >= ownerWait) finishConnect();
}

void Mqtt::handleMessage(const char* topic, JsonDocument& doc) {
  if (channelOf(ownerTopics, topic) >= 0) {
    const char* owner = doc["board"] | "";
    if (owner[0] == '\0' || retired) return;
    if (boardId == owner || strcmp(owner, unreadBoardId) == 0) {
      if (ownedCallback != nullptr) ownedCallback();
      return;
    }
    Serial.printf("owned by board %s, retiring\n", owner);
    String newOwner = owner;
    retired = true;
    ownerPending = false;
    client.disconnect();
    retireCallback(newOwner);
    return;
  }
  int16_t index = channelOf(actionTopics, topic);
  if (retired || index < 0) return;
  mqttCallback(doc, legacy ? (doc["index"] | 0) : index);
  send(reactionTopics[index].c_str(), doc);
}

bool Mqtt::sendState(const JsonDocument& doc, uint8_t channel) {
  return send(stateTopics[legacy || channel >= channelCount ? 0 : channel].c_str(), doc, true);
}

bool Mqtt::send(const char* topic, const JsonDocument& doc, bool retained) {
  if (retired || !isConnected()) return false;
  if (measureJson(doc) >= maxPayload) return false;
  char payload[maxPayload];
  size_t length = serializeJson(doc, payload, sizeof(payload));
  Serial.printf("sending %s\n", payload);
  return client.publish(topic, reinterpret_cast<const uint8_t*>(payload), length, retained);
}

unsigned long Mqtt::offlineTime() {
  return isConnected() ? 0 : millis() - connectedTimer;
}
