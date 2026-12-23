#include "Http.h"
#include "Mqtt.h"
#include "SetupCipher.h"
#ifdef ESP8266
#include <bearssl/bearssl_hmac.h>
#else
#include <mbedtls/md.h>
#include <esp_random.h>
#endif

namespace {
#ifdef ESP8266
ESP8266WebServer server(80);
#else
WebServer server(80);
#endif

Http::CallbackFunction callback;
Http::SettingFunction switchModeCallback = nullptr;
bool signedOnly = false;

const String JSON_CONTENT_TYPE = "application/json";
const String FAILURE_JSON = "{\"success\":false}";
const uint8_t nonceCount = 8;
const unsigned long nonceTime = 10 * 1000;
String nonces[nonceCount];
unsigned long nonceTimers[nonceCount];
uint8_t nonceIndex = 0;
bool serverStarted = false;
const unsigned long restartDelay = 1000;
bool restartPending = false;
unsigned long restartTimer = 0;
bool mdnsStarted = false;
String about;
const unsigned int maxSettingLength = 64;
const uint32_t maxPort = 65535;
bool homeAssistantChanged = false;

String toHex(const uint8_t* bytes, size_t length) {
  const char* digits = "0123456789abcdef";
  String hex;
  hex.reserve(length * 2);
  for (size_t i = 0; i < length; i++) {
    hex += digits[bytes[i] >> 4];
    hex += digits[bytes[i] & 0x0f];
  }
  return hex;
}

String sign(const String& secret, const String& message) {
  uint8_t out[32];
#ifdef ESP8266
  br_hmac_key_context key;
  br_hmac_key_init(&key, &br_sha256_vtable, secret.c_str(), secret.length());
  br_hmac_context hmac;
  br_hmac_init(&hmac, &key, 0);
  br_hmac_update(&hmac, message.c_str(), message.length());
  br_hmac_out(&hmac, out);
#else
  mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),
                  (const unsigned char*)secret.c_str(), secret.length(),
                  (const unsigned char*)message.c_str(), message.length(), out);
#endif
  return toHex(out, sizeof(out));
}

void fillRandom(uint8_t* bytes, size_t length) {
#ifdef ESP8266
  ESP.random(bytes, length);
#else
  esp_fill_random(bytes, length);
#endif
}

bool sameText(const String& a, const String& b) {
  if (a.length() != b.length()) return false;
  uint8_t diff = 0;
  for (size_t i = 0; i < a.length(); i++) {
    diff |= a[i] ^ b[i];
  }
  return diff == 0;
}

bool useNonce(const String& nonce) {
  for (uint8_t i = 0; i < nonceCount; i++) {
    if (!nonces[i].isEmpty() && nonces[i] == nonce) {
      nonces[i] = "";
      return millis() - nonceTimers[i] < nonceTime;
    }
  }
  return false;
}

bool isSecret(const String& secret) {
  if (secret.length() != 64) return false;
  for (size_t i = 0; i < secret.length(); i++) {
    if (!isDigit(secret[i]) && (secret[i] < 'a' || secret[i] > 'f')) return false;
  }
  return true;
}

bool isAuthorized(const String& body) {
  if (!server.hasHeader("Authorization")) return false;
  String auth = server.header("Authorization");
  int split = auth.indexOf(':');
  if (!auth.startsWith("HMAC ") || split < 0) return false;
  String nonce = auth.substring(5, split);
  String secret = Persistence::get(Persistence::SECRET);
  return isSecret(secret) && useNonce(nonce) && sameText(sign(secret, nonce + body), auth.substring(split + 1));
}

String newNonce() {
  uint8_t bytes[16];
  fillRandom(bytes, sizeof(bytes));
  String nonce = toHex(bytes, sizeof(bytes));
  nonces[nonceIndex] = nonce;
  nonceTimers[nonceIndex] = millis();
  nonceIndex = (nonceIndex + 1) % nonceCount;
  return nonce;
}

String successWithNonce() {
  return "{\"success\":true,\"nonce\":\"" + newNonce() + "\"}";
}

void handleNonce() {
  if (!signedOnly) {
    server.send(404, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  server.send(200, JSON_CONTENT_TYPE, "{\"nonce\":\"" + newNonce() + "\"}");
}

void handleAbout() {
  if (signedOnly || about.isEmpty()) {
    server.send(404, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  server.send(200, JSON_CONTENT_TYPE, about);
}

void handleRekey() {
  String body = server.arg("plain");
  if (!signedOnly || !isAuthorized(body)) {
    server.send(401, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  StaticJsonDocument<256> doc;
  String secret = deserializeJson(doc, body) ? "" : doc["secret"] | "";
  if (!isSecret(secret)) {
    server.send(400, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  if (secret != Persistence::get(Persistence::SECRET)) Persistence::persist(Persistence::SECRET, secret);
  server.send(200, JSON_CONTENT_TYPE, successWithNonce());
}

void handleBroker() {
  String body = server.arg("plain");
  if (!signedOnly || !isAuthorized(body)) {
    server.send(401, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  StaticJsonDocument<384> doc;
  if (deserializeJson(doc, body)) {
    server.send(400, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  String broker = doc[Persistence::MQTT_BROKER] | "";
  String user = doc[Persistence::MQTT_USER] | "";
  String password = doc[Persistence::MQTT_PASSWORD] | "";
  if (broker.isEmpty() || user.isEmpty()) {
    server.send(400, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  Persistence::set(Persistence::PENDING_BROKER, broker);
  Persistence::set(Persistence::PENDING_USER, user);
  Persistence::set(Persistence::PENDING_PASSWORD, password);
  Persistence::save();
  server.send(200, JSON_CONTENT_TYPE, successWithNonce());
  restartPending = true;
  restartTimer = millis();
}

void handleHomeAssistant() {
  String body = server.arg("plain");
  if (!signedOnly || !isAuthorized(body)) {
    server.send(401, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  StaticJsonDocument<384> doc;
  if (deserializeJson(doc, body)) {
    server.send(400, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  bool hasLogin = doc.containsKey(Persistence::HA_BROKER);
  bool hasSwitch = doc[Persistence::HA_ENABLED].is<bool>();
  String broker = doc[Persistence::HA_BROKER] | "";
  uint32_t port = doc[Persistence::HA_PORT] | 0;
  String user = doc[Persistence::HA_USER] | "";
  String password = doc[Persistence::HA_PASSWORD] | "";
  bool tooLong = broker.length() > maxSettingLength || user.length() > maxSettingLength || password.length() > maxSettingLength;
  if ((!hasLogin && !hasSwitch) || tooLong || (!broker.isEmpty() && (port == 0 || port > maxPort))) {
    server.send(400, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  if (hasLogin && broker.isEmpty()) {
    Persistence::remove(Persistence::HA_BROKER);
    Persistence::remove(Persistence::HA_PORT);
    Persistence::remove(Persistence::HA_USER);
    Persistence::remove(Persistence::HA_PASSWORD);
  } else if (hasLogin) {
    Persistence::set(Persistence::HA_BROKER, broker);
    Persistence::set(Persistence::HA_PORT, String(port));
    Persistence::set(Persistence::HA_USER, user);
    Persistence::set(Persistence::HA_PASSWORD, password);
  }
  if (hasSwitch) Persistence::set(Persistence::HA_ENABLED, String(doc[Persistence::HA_ENABLED].as<bool>()));
  Persistence::save();
  homeAssistantChanged = true;
  server.send(200, JSON_CONTENT_TYPE, successWithNonce());
}

void handleSwitchMode() {
  String body = server.arg("plain");
  if (!signedOnly || !isAuthorized(body)) {
    server.send(401, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  StaticJsonDocument<256> doc;
  if (deserializeJson(doc, body) || switchModeCallback == nullptr || !switchModeCallback(doc)) {
    server.send(400, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  server.send(200, JSON_CONTENT_TYPE, successWithNonce());
}

void handleRequest() {
  if (server.method() != HTTP_POST) {
    server.send(405, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  String body = server.arg("plain");
  if (!signedOnly) {
    server.send(200, JSON_CONTENT_TYPE, SetupCipher::handle(body, callback));
    return;
  }
  if (!isAuthorized(body)) {
    server.send(401, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  StaticJsonDocument<Mqtt::requestSize> doc;
  DeserializationError error = deserializeJson(doc, body);
  if (error) {
    server.send(400, JSON_CONTENT_TYPE, FAILURE_JSON);
    return;
  }
  callback(doc);
  doc["nonce"] = newNonce();
  String resp;
  serializeJson(doc, resp);
  server.send(200, JSON_CONTENT_TYPE, resp);
}
}

void Http::init(CallbackFunction function, bool requireSignature) {
  callback = function;
  signedOnly = requireSignature;
  if (!serverStarted) {
    server.on("/nonce", HTTP_GET, handleNonce);
    server.on("/about", HTTP_GET, handleAbout);
    server.on("/rekey", HTTP_POST, handleRekey);
    server.on("/broker", HTTP_POST, handleBroker);
    server.on("/homeassistant", HTTP_POST, handleHomeAssistant);
    server.on("/switchmode", HTTP_POST, handleSwitchMode);
    server.on("/", handleRequest);
    server.begin();
    serverStarted = true;
  }
  if (signedOnly && !mdnsStarted) mdnsStarted = MDNS.begin(Persistence::get(Persistence::ID).c_str());
}

void Http::setAbout(const String& json) {
  about = json;
}

void Http::onSwitchMode(SettingFunction function) {
  switchModeCallback = function;
}

bool Http::takeHomeAssistantChange() {
  bool changed = homeAssistantChanged;
  homeAssistantChanged = false;
  return changed;
}

bool Http::restartRequested() {
  return restartPending && millis() - restartTimer >= restartDelay;
}

void Http::stopMdns() {
  if (!mdnsStarted) return;
  MDNS.end();
  mdnsStarted = false;
}

void Http::poll() {
  server.handleClient();
#ifdef ESP8266
  if (mdnsStarted) MDNS.update();
#endif
}
