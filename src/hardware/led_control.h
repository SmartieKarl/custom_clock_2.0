#pragma once

#include <FastLED.h>
#include <stdint.h>
#include <freertos/FreeRTOS.h>

static constexpr uint8_t NUM_LEDS = 144;

class LEDControl
{
  public:
    LEDControl();

    void begin();
    void update();

    bool getUserOverride() const;
    void setUserOverride(bool override);

    bool getUserEnabled() const;
    void setUserEnabled(bool enabled);

    CRGB getUserColor() const;
    void setUserColor(CRGB color);

    uint8_t getUserBrightness() const;
    void setUserBrightness(uint8_t brightness);

    CRGB getSystemColor() const;
    void setSystemColor(CRGB color);

    uint8_t getSystemBrightness() const;
    void setSystemBrightness(uint8_t brightness);

    bool getSystemEnabled() const;
    void setSystemEnabled(bool enabled);

    uint32_t getUserAnimationSpeedMs() const;
    void setUserAnimationSpeedMs(uint32_t speedMs);

  private:
    mutable portMUX_TYPE stateMux_ = portMUX_INITIALIZER_UNLOCKED;
    bool userOverride_ = false;
    bool userEnabled_ = true;
    CRGB userColor_ = CRGB::White;
    uint8_t userBrightness_ = 255;
    uint32_t userAnimationSpeedMs_ = 0;
    bool systemEnabled_ = false;
    CRGB systemColor_ = CRGB::Black;
    uint8_t systemBrightness_ = 255;
    bool dirty_ = true;
    CRGB leds_[NUM_LEDS];
};

extern LEDControl ledControl;