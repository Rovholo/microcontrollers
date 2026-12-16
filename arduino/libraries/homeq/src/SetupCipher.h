#ifndef SETUP_CIPHER_H
#define SETUP_CIPHER_H

#include <Arduino.h>
#include <ArduinoJson.h>

class SetupCipher {
public:
  typedef void (*CallbackFunction)(JsonDocument& doc);
  static bool begin();
  static String publicKey();
  static String handle(const String& envelope, CallbackFunction callback);
  static void end();
};

#endif
