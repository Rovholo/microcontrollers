#include <Homeq.h>

const uint8_t relays[] = {4};
const uint8_t inputs[] = {10};

const Board board = {
  .led = 11,
  .button = 1,
  .buttonMode = INPUT_PULLUP,
  .buttonPressed = LOW,
  .relays = relays,
  .inputs = inputs,
  .channels = 1,
  .inputMode = INPUT,
  .inputActive = HIGH,
  .defaultType = DeviceType::LIGHT,
  .temperaturePin = 3,
  .maxTemperature = 75,
  .meter = MeterType::BL0942,
  .meterRxSda = 7,
  .meterTxScl = 6,
  .maxCurrent = 16,
  .maxTotalCurrent = 16,
};

void setup() {
  Homeq::begin(board);
}

void loop() {
  Homeq::loop();
}
