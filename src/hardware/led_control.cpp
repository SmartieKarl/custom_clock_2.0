#include "led_control.h"

#include "config.h"

LEDControl ledControl;

LEDControl::LEDControl() = default;

void LEDControl::begin()
{
    FastLED.addLeds<SK6812, Pins::RGB_DIN, GRB>(leds_, NUM_LEDS).setRgbw(RgbwDefault());
    FastLED.setMaxPowerInVoltsAndMilliamps(5, 1500);
    portENTER_CRITICAL(&stateMux_);
    dirty_ = true;
    portEXIT_CRITICAL(&stateMux_);
}

void LEDControl::update()
{
    CRGB color;
    uint8_t brightness;
    bool enabled;

    portENTER_CRITICAL(&stateMux_);
    if (!dirty_)
    {
        portEXIT_CRITICAL(&stateMux_);
        return;
    }

    if (userOverride_)
    {
        color = userColor_;
        brightness = userBrightness_;
        enabled = userEnabled_;
    }
    else
    {
        color = systemColor_;
        brightness = systemBrightness_;
        enabled = systemEnabled_;
    }
    dirty_ = false;
    portEXIT_CRITICAL(&stateMux_);

    fill_solid(leds_, NUM_LEDS, enabled ? color : CRGB::Black);
    FastLED.setBrightness(brightness);
    FastLED.show();
}

bool LEDControl::getUserOverride() const
{
    portENTER_CRITICAL(&stateMux_);
    const bool value = userOverride_;
    portEXIT_CRITICAL(&stateMux_);
    return value;
}

void LEDControl::setUserOverride(bool override)
{
    portENTER_CRITICAL(&stateMux_);
    if (userOverride_ != override)
    {
        userOverride_ = override;
        dirty_ = true;
    }
    portEXIT_CRITICAL(&stateMux_);
}

bool LEDControl::getUserEnabled() const
{
    portENTER_CRITICAL(&stateMux_);
    const bool value = userEnabled_;
    portEXIT_CRITICAL(&stateMux_);
    return value;
}

void LEDControl::setUserEnabled(bool enabled)
{
    portENTER_CRITICAL(&stateMux_);
    if (!userOverride_ || userEnabled_ != enabled)
        dirty_ = true;
    userOverride_ = true;
    userEnabled_ = enabled;
    portEXIT_CRITICAL(&stateMux_);
}

CRGB LEDControl::getUserColor() const
{
    portENTER_CRITICAL(&stateMux_);
    const CRGB value = userColor_;
    portEXIT_CRITICAL(&stateMux_);
    return value;
}

void LEDControl::setUserColor(CRGB color)
{
    portENTER_CRITICAL(&stateMux_);
    if (!userOverride_ || userColor_.r != color.r ||
        userColor_.g != color.g || userColor_.b != color.b)
        dirty_ = true;
    userOverride_ = true;
    userColor_ = color;
    portEXIT_CRITICAL(&stateMux_);
}

uint8_t LEDControl::getUserBrightness() const
{
    portENTER_CRITICAL(&stateMux_);
    const uint8_t value = userBrightness_;
    portEXIT_CRITICAL(&stateMux_);
    return value;
}

void LEDControl::setUserBrightness(uint8_t brightness)
{
    portENTER_CRITICAL(&stateMux_);
    if (!userOverride_ || userBrightness_ != brightness)
        dirty_ = true;
    userOverride_ = true;
    userBrightness_ = brightness;
    portEXIT_CRITICAL(&stateMux_);
}

CRGB LEDControl::getSystemColor() const
{
    portENTER_CRITICAL(&stateMux_);
    const CRGB value = systemColor_;
    portEXIT_CRITICAL(&stateMux_);
    return value;
}

void LEDControl::setSystemColor(CRGB color)
{
    portENTER_CRITICAL(&stateMux_);
    if (systemColor_.r != color.r || systemColor_.g != color.g ||
        systemColor_.b != color.b)
    {
        systemColor_ = color;
        if (!userOverride_)
            dirty_ = true;
    }
    portEXIT_CRITICAL(&stateMux_);
}

uint8_t LEDControl::getSystemBrightness() const
{
    portENTER_CRITICAL(&stateMux_);
    const uint8_t value = systemBrightness_;
    portEXIT_CRITICAL(&stateMux_);
    return value;
}

void LEDControl::setSystemBrightness(uint8_t brightness)
{
    portENTER_CRITICAL(&stateMux_);
    if (systemBrightness_ != brightness)
    {
        systemBrightness_ = brightness;
        if (!userOverride_)
            dirty_ = true;
    }
    portEXIT_CRITICAL(&stateMux_);
}

bool LEDControl::getSystemEnabled() const
{
    portENTER_CRITICAL(&stateMux_);
    const bool value = systemEnabled_;
    portEXIT_CRITICAL(&stateMux_);
    return value;
}

void LEDControl::setSystemEnabled(bool enabled)
{
    portENTER_CRITICAL(&stateMux_);
    if (systemEnabled_ != enabled)
    {
        systemEnabled_ = enabled;
        if (!userOverride_)
            dirty_ = true;
    }
    portEXIT_CRITICAL(&stateMux_);
}

uint32_t LEDControl::getUserAnimationSpeedMs() const
{
    portENTER_CRITICAL(&stateMux_);
    const uint32_t value = userAnimationSpeedMs_;
    portEXIT_CRITICAL(&stateMux_);
    return value;
}

void LEDControl::setUserAnimationSpeedMs(uint32_t speedMs)
{
    portENTER_CRITICAL(&stateMux_);
    if (!userOverride_ || userAnimationSpeedMs_ != speedMs)
        dirty_ = true;
    userOverride_ = true;
    userAnimationSpeedMs_ = speedMs;
    portEXIT_CRITICAL(&stateMux_);
}
