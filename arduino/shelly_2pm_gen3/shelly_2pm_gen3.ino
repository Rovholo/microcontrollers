#include <Homeq.h>

const uint8_t relays[] = {5, 3};
const uint8_t inputs[] = {18, 10};

const Board board = {
  .led = 2,
  .button = 19,
  .buttonMode = INPUT_PULLUP,
  .buttonPressed = LOW,
  .relays = relays,
  .inputs = inputs,
  .channels = 2,
  .inputMode = INPUT,
  .inputActive = HIGH,
  .defaultType = DeviceType::LIGHT,
  .temperaturePin = 4,
  .maxTemperature = 70,
  .meter = MeterType::ADE7953,
  .meterRxSda = 6,
  .meterTxScl = 7,
  .maxCurrent = 10,
  .maxTotalCurrent = 16,
  .temperatureSeriesOhms = 32000,
};

void setup() {
  Homeq::begin(board);
}

void loop() {
  Homeq::loop();
}
