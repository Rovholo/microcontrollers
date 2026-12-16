#include "BleSetup.h"
#include "SetupCipher.h"

#if defined(ESP32) && defined(CONFIG_BT_ENABLED)

#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

namespace {
const char* serviceUuid = "6b9f0001-3c5e-4f8a-9d2b-7e1a4c6d8f00";
const char* aboutUuid = "6b9f0002-3c5e-4f8a-9d2b-7e1a4c6d8f00";
const char* requestUuid = "6b9f0003-3c5e-4f8a-9d2b-7e1a4c6d8f00";
const char* replyUuid = "6b9f0004-3c5e-4f8a-9d2b-7e1a4c6d8f00";
const uint8_t firstChunk = 0x01;
const uint8_t lastChunk = 0x02;
const size_t chunkSize = 19;
const size_t maxRequest = 2048;

bool started = false;
BleSetup::CallbackFunction callback = nullptr;
BLEServer* server = nullptr;
BLECharacteristic* replyCharacteristic = nullptr;
String incoming;
String request;
volatile bool requestReady = false;
volatile bool restartAdvertising = false;

void sendReply(const String& reply) {
  if (replyCharacteristic == nullptr) return;
  size_t length = reply.length();
  size_t offset = 0;
  do {
    size_t part = length - offset < chunkSize ? length - offset : chunkSize;
    uint8_t frame[chunkSize + 1];
    frame[0] = (offset == 0 ? firstChunk : 0) | (offset + part >= length ? lastChunk : 0);
    memcpy(frame + 1, reply.c_str() + offset, part);
    replyCharacteristic->setValue(frame, part + 1);
    replyCharacteristic->notify();
    offset += part;
    delay(15);
  } while (offset < length);
}

class RequestCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* characteristic) override {
    if (requestReady) return;
    String value = characteristic->getValue();
    if (value.length() == 0) return;
    uint8_t flags = (uint8_t)value[0];
    if (flags & firstChunk) incoming = "";
    if (incoming.length() + value.length() > maxRequest) {
      incoming = "";
      return;
    }
    incoming += value.substring(1);
    if (flags & lastChunk) {
      request = incoming;
      incoming = "";
      requestReady = true;
    }
  }
};

class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer*) override {
    Serial.println("ble setup: phone connected");
  }

  void onDisconnect(BLEServer*) override {
    incoming = "";
    restartAdvertising = true;
  }
};
}

bool BleSetup::available() {
  return true;
}

void BleSetup::begin(const String& name, const String& about, CallbackFunction function) {
  if (started) return;
  callback = function;
  BLEDevice::init(name.c_str());
  server = BLEDevice::createServer();
  server->setCallbacks(new ServerCallbacks());
  BLEService* service = server->createService(serviceUuid);
  BLECharacteristic* aboutCharacteristic = service->createCharacteristic(aboutUuid, BLECharacteristic::PROPERTY_READ);
  aboutCharacteristic->setValue(about);
  BLECharacteristic* requestCharacteristic = service->createCharacteristic(
      requestUuid, BLECharacteristic::PROPERTY_WRITE);
  requestCharacteristic->setCallbacks(new RequestCallbacks());
  replyCharacteristic = service->createCharacteristic(replyUuid, BLECharacteristic::PROPERTY_NOTIFY);
  replyCharacteristic->addDescriptor(new BLE2902());
  service->start();
  BLEAdvertising* advertising = BLEDevice::getAdvertising();
  advertising->addServiceUUID(serviceUuid);
  advertising->setScanResponse(true);
  BLEDevice::startAdvertising();
  started = true;
  Serial.printf("ble setup: advertising as %s\n", name.c_str());
}

void BleSetup::poll() {
  if (!started) return;
  if (restartAdvertising) {
    restartAdvertising = false;
    BLEDevice::startAdvertising();
  }
  if (!requestReady) return;
  String text = request;
  request = "";
  sendReply(SetupCipher::handle(text, callback));
  requestReady = false;
}

void BleSetup::end() {
  if (!started) return;
  started = false;
  BLEDevice::deinit(true);
  server = nullptr;
  replyCharacteristic = nullptr;
  Serial.println("ble setup: bluetooth off");
}

#else

bool BleSetup::available() {
  return false;
}

void BleSetup::begin(const String&, const String&, CallbackFunction) {}

void BleSetup::poll() {}

void BleSetup::end() {}

#endif
