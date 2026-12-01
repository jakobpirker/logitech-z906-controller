#pragma once

#include <Adafruit_NeoPixel.h>

class RgbStatusLed {
public:
  // Constructor: Initializes the NeoPixel object but doesn't start it yet
  RgbStatusLed(uint8_t led_pin)
    : led_(1, led_pin, NEO_GRB + NEO_KHZ800) {}

  // Initialization method (must be called in `setup()`)
  void init() {
    led_.begin();
    led_.setBrightness(m_brightness);  // Set default brightness
    led_.show();  // Turn off LEDs initially
  }

  // Set LED ON/OFF
  void setPowerState(bool state) {
    power_on_ = state;
    if (power_on_) {
      led_.setPixelColor(0, color_);
    } else {
      led_.clear();  // Turn off LED
    }
    led_.show();
  }

  // Change LED Color
  void setColor(uint8_t red, uint8_t green, uint8_t blue) {
    color_ = led_.Color(red, green, blue);
    led_.setPixelColor(0, color_);
    if (power_on_) {
      led_.show();
    }
  }

  // Set LED brightness (0 - 255)
  void setBrightness(uint8_t brightness) {
    m_brightness = brightness;
    led_.setBrightness(m_brightness);
    if (power_on_) {
      led_.show();  // Apply brightness immediately if LED is on
    }
  }

private:
  uint32_t color_ = 0;
  bool power_on_ = false;
  uint8_t m_brightness = 255;  // Default to full brightness
  Adafruit_NeoPixel led_;  // NeoPixel object (1 LED)
};