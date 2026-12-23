#include <Homeq.h>

const uint8_t relays[] = {13, 12};
const uint8_t inputs[] = {5, 18};

const Board board = {
  .led = 0,
  .button = 4,
  .buttonMode = INPUT_PULLUP,
  .buttonPressed = LOW,
  .relays = relays,
  .inputs = inputs,
  .channels = 2,
  .inputMode = INPUT,
  .inputActive = HIGH,
  .defaultType = DeviceType::LIGHT,
  .temperaturePin = 35,
  .maxTemperature = 80,
  .meter = MeterType::ADE7953,
  .meterRxSda = 26,
  .meterTxScl = 25,
  .maxCurrent = 10,
  .maxTotalCurrent = 16,
};

void setup() {
  Homeq::begin(board);
}

void loop() {
  Homeq::loop();
}
