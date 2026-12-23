#include <Homeq.h>

const uint8_t inputs[] = {6};

const DimmerPins dimmer = {
  .rx = 1,
  .tx = 10,
  .boot = 5,
  .reset = 4,
  .secondInput = 3,
  .maxWatts = 220,
};

const Board board = {
  .led = 19,
  .button = 7,
  .buttonMode = INPUT_PULLUP,
  .buttonPressed = LOW,
  .relays = nullptr,
  .inputs = inputs,
  .channels = 1,
  .inputMode = INPUT,
  .inputActive = HIGH,
  .defaultType = DeviceType::LIGHT,
  .temperaturePin = 0,
  .maxTemperature = 83,
  .meter = MeterType::NONE,
  .temperatureBeta = 3950,
  .dimmer = &dimmer,
};

void setup() {
  Homeq::begin(board);
}

void loop() {
  Homeq::loop();
}
