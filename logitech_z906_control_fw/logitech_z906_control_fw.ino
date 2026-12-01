#ifndef ZIGBEE_MODE_ED
// Settings required for this sketch:
// Zigbee Mode: Set to Zigbee ED (End Device) in the Tools menu.
// Partition Scheme: Set to Zigbee 4MB with SPIFFS.
#error "Zigbee End Device mode is not selected in Tools -> Zigbee Mode"
#endif

#include <Adafruit_NeoPixel.h>
#include <Ticker.h>

#include "Zigbee.h"
#include "logitech_z906.hpp"
#include "rgb_status_led.hpp"

constexpr uint8_t POWER_PIN = 6;
constexpr uint8_t VOLUME_STEP = 6;
constexpr int ZIGBEE_ENDPOINT_ID = 1;  // 1 for Ikea TRADFRI bulb GU10 WW 345lm
constexpr unsigned long IDENTIFY_COOLDOWN_MS = 5000;

void setPowerPin(bool power) { digitalWrite(POWER_PIN, power ? HIGH : LOW); }

ZigbeeDimmableLight zb_volume_control(ZIGBEE_ENDPOINT_ID);
LogitechZ906 z906(Serial1, setPowerPin, true);
RgbStatusLed status_led(8);
Ticker audio_effect_updater;
unsigned long start_identify = 0;

void updateAudioEffect() {
  if (z906.getPowerState()) {
    StatusResponse status;
    if (z906.getStatus(status) &&
        status.digital_signal_status ==
            static_cast<uint8_t>(AmplifierDigitalStatus::DETECTED_51)) {
      z906.sendCommand(Command::SET_EFFECT_DISABLED);
    } else {
      z906.sendCommand(Command::SET_EFFECT_41);
    }
  }
}

void updateHardware(bool power, uint8_t brightness) {
  if (power != z906.getPowerState()) {
    z906.setPowerState(power);
  }
  // power=0 comes with volume=0 from home assistant), prevent setting volume
  else if (z906.getPowerState() && brightness != 0) {
    StatusResponse status;
    if (z906.getStatus(status)) {
      // 255 is set by home assistant in case of an unknown brightness state
      if (brightness == 255) {
        zb_volume_control.setLightLevel(status.volume_all * VOLUME_STEP);
      } else if (status.volume_all != brightness / VOLUME_STEP) {
        status.volume_all = brightness / VOLUME_STEP;
        z906.setStatus(status);
      }
    }
  }
}

void onIdentify(uint16_t time) {
  // the identify command is sent every second with decreasing time values, only
  // react to it once
  if (millis() - start_identify > IDENTIFY_COOLDOWN_MS) {
    StatusResponse status;
    if (z906.getStatus(status)) {
      start_identify = millis();
      uint8_t original_volume = status.volume_all;
      status.volume_all = 10;
      z906.setStatus(status);
      z906.startSpeakerTest(TestSpeaker::ALL);
      delay(500);
      z906.stopSpeakerTest();
      status.volume_all = original_volume;
      z906.setStatus(status);
      zb_volume_control.setLightLevel(original_volume * VOLUME_STEP);
    }
  }
}

void setup() {
  pinMode(POWER_PIN, OUTPUT);
  status_led.init();
  status_led.setColor(255, 0, 0);
  status_led.setBrightness(5);
  status_led.setPowerState(true);

  Serial.begin(115200);
  while (!Serial);

  // use a known device, that implements the identify cluster
  zb_volume_control.setManufacturerAndModel("IKEA of Sweden",
                                            "TRADFRI bulb GU10 WW 345lm");
  zb_volume_control.onLightChange(updateHardware);
  zb_volume_control.onIdentify(onIdentify);

  Serial.println("Starting Zigbee RGB...");
  Zigbee.addEndpoint(&zb_volume_control);
  if (!Zigbee.begin()) {
    Serial.println("Zigbee failed to start! Rebooting...");
    ESP.restart();
  }

  audio_effect_updater.attach(5.0, updateAudioEffect);
  status_led.setPowerState(false);

  z906.sendCommand(Command::SET_INPUT_3);
  z906.sendCommand(Command::SET_EFFECT_41);
  z906.setPowerState(false);

  // sync current state on startup
  zb_volume_control.setLightState(z906.getPowerState());
  StatusResponse status;
  if (z906.getStatus(status)) {
    zb_volume_control.setLightLevel(status.volume_all * VOLUME_STEP);
  }
}

void loop() {}
