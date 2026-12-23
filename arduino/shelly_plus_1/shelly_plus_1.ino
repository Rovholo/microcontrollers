#include <Homeq.h>

const uint8_t relays[] = {26};
const uint8_t inputs[] = {4};

const Board board = {
  .led = 0,
  .button = 25,
  .buttonMode = INPUT_PULLUP,
  .buttonPressed = LOW,
  .relays = relays,
  .inputs = inputs,
  .channels = 1,
  .inputMode = INPUT,
  .inputActive = HIGH,
  .defaultType = DeviceType::GARAGE_DOOR,
  .temperaturePin = 32,
  .maxTemperature = 75,
};

void setup() {
  Homeq::begin(board);
}

void loop() {
  Homeq::loop();
}
