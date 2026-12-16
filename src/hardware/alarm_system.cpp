#include "alarm_system.h"
#include "config.h"
#include "led_config.h"
#include <Wire.h>

#include "audio_control.h"
#include "rfid_control.h"
#include "scheduler.h"
#include "timekeeper.h"
#include "ui_clock.h"
#include "utils.h"
#include "log.h"
#include <Preferences.h>
#include <cstring>

extern CRGB leds[NUM_LEDS];

AlarmSystem alarmSystem; // Global shared instance

#define DS3231_ADDRESS 0x68
#define DS3231_CONTROL 0x0E
#define DS3231_ALARM1 0x07

namespace
{
const CRGB SUNRISE_COLOR(255, 200, 120);

uint8_t toBcd(uint8_t value)
{
    return static_cast<uint8_t>((value / 10) << 4 | (value % 10));
}

// Workaround for a bug in internal RTC alarm register writing when the SQW/INT pin is configured.
bool writeRTCAlarm1(uint8_t hour, uint8_t minute, bool enabled)
{
    Wire.beginTransmission(DS3231_ADDRESS);
    Wire.write(DS3231_ALARM1);
    Wire.write(0);
    Wire.write(toBcd(minute));
    Wire.write(toBcd(hour));
    Wire.write(0x80);
    const uint8_t alarmWriteStatus = Wire.endTransmission();
    if (alarmWriteStatus != 0)
    {
        Serial.printf("Failed to write RTC alarm registers (I2C error %u).\n", alarmWriteStatus);
        return false;
    }

    Wire.beginTransmission(DS3231_ADDRESS);
    Wire.write(DS3231_CONTROL);
    const uint8_t controlAddressStatus = Wire.endTransmission(false);
    if (controlAddressStatus != 0)
    {
        Serial.printf("Failed to select RTC control register (I2C error %u).\n", controlAddressStatus);
        return false;
    }

    if (Wire.requestFrom(DS3231_ADDRESS, 1) != 1)
    {
        Serial.println("Failed to read RTC control register.");
        return false;
    }

    uint8_t control = Wire.read();
    control = enabled ? control | 0x01 : control & static_cast<uint8_t>(~0x01);

    Wire.beginTransmission(DS3231_ADDRESS);
    Wire.write(DS3231_CONTROL);
    Wire.write(control);
    const uint8_t controlWriteStatus = Wire.endTransmission();
    if (controlWriteStatus != 0)
    {
        Serial.printf("Failed to update RTC alarm enable state (I2C error %u).\n", controlWriteStatus);
        return false;
    }

    return true;
}
} // namespace

// Constructor
AlarmSystem::AlarmSystem()
    : ringing_(false), alarm_({0, 00, false}), taskHandle_(NULL)
{
}

// Initialize the alarm system
bool AlarmSystem::begin(RTC_DS3231 &rtc)
{
    rtc_ = &rtc;
    Preferences prefs;
    if (prefs.begin("alarm", false))
    {
        alarmVolume_ = prefs.getUChar("volume", alarmVolume_);
        sunriseEnabled_ = prefs.getBool("sunrise", false);
        if (prefs.isKey("playMode"))
        {
            alarmIntervalMinutes_ = prefs.getUShort("intervalMinutes", 0);
            if (alarmIntervalMinutes_ > 120)
                alarmIntervalMinutes_ = 0;
            const uint8_t playMode = prefs.getUChar("playMode", 0);
            alarmTrackMode_ = playMode <= 2
                ? static_cast<AlarmTrackMode>(playMode)
                : AlarmTrackMode::SelectedTrack;
        }
        else
        {
            const bool oldSnoozeEnabled = prefs.getBool("snoozeEnabled", false);
            const bool oldRandomTrack = prefs.getBool("randomTrack", false);
            alarmIntervalMinutes_ = oldSnoozeEnabled
                ? prefs.getUShort("snoozeMinutes", 10)
                : 0;
            if (alarmIntervalMinutes_ > 120)
                alarmIntervalMinutes_ = 0;
            const uint8_t oldSnoozeMode = prefs.getUChar("snoozeMode", 0);
            alarmTrackMode_ = oldSnoozeEnabled
                ? (oldSnoozeMode == 0 ? AlarmTrackMode::SelectedTrack : AlarmTrackMode::ShufflePlaylist)
                : (oldRandomTrack ? AlarmTrackMode::ShufflePlaylist
                                  : AlarmTrackMode::SelectedTrack);
        }
        const String track = prefs.getString("track", DEFAULT_ALARM_TRACK_FILE_PATH);
        if (isValidSdPath(track.c_str()) && track.length() < sizeof(alarmTrackFilePath_))
        {
            std::strncpy(alarmTrackFilePath_, track.c_str(), sizeof(alarmTrackFilePath_) - 1);
            alarmTrackFilePath_[sizeof(alarmTrackFilePath_) - 1] = '\0';
        }
        const String secondTrack = prefs.getString("track2", "");
        if (isValidSdPath(secondTrack.c_str()) && secondTrack.length() < sizeof(alarmSecondTrackFilePath_))
        {
            std::strncpy(alarmSecondTrackFilePath_, secondTrack.c_str(),
                         sizeof(alarmSecondTrackFilePath_) - 1);
            alarmSecondTrackFilePath_[sizeof(alarmSecondTrackFilePath_) - 1] = '\0';
        }
        prefs.end();
    }

    // Read and set alarm state
    DateTime rtcAlarm = rtc_->getAlarm1();
    alarm_.hour = rtcAlarm.hour();
    alarm_.minute = rtcAlarm.minute();
    alarm_.enabled = isRTCAlarmEnabled_();

    if (!scheduler.registerCallback(
            "alarm",
            [](void *context)
            {
                static_cast<AlarmSystem *>(context)->triggerAlarm();
            },
            this))
        return false;

    if (!scheduler.registerCallback(
            "sunrise",
            [](void *context)
            {
                AlarmSystem *instance = static_cast<AlarmSystem *>(context);
                if (!instance->ringing())
                    instance->updateSunriseLighting_();
            },
            this))
        return false;

    scheduler.setTimestamps("sunrise", sunriseEnabled_ && alarm_.enabled
                                           ? std::initializer_list<int16_t>{2460}
                                           : std::initializer_list<int16_t>{});

    // Initialize the alarm task
    xTaskCreatePinnedToCore(
        taskRunner_,
        "AlarmTask",
        2048,
        this,
        2,
        &taskHandle_,
        1);

    if (alarm_.enabled)
    {
        scheduler.setTimestamps("alarm", {alarm_.timestamp()});
        updateSunriseLighting_();

        // Power loss safety to re-trigger alarm
        if (rtc_->alarmFired(RTC_ALARM_NUM_))
            triggerAlarm();
    }
    else
    {
        scheduler.setTimestamps("alarm", {});
        turnOffSunriseLighting_();
        rtc_->clearAlarm(RTC_ALARM_NUM_);
    }

    return true;
}

// Sets off the alarm and notifies the alarm task to run
void AlarmSystem::triggerAlarm()
{
    const uint32_t alarmTriggeredAt = millis();
    audioControl.setVolume(alarmVolume_);
    const bool playbackStarted = audioControl.startAlarmPlayback(
        alarmTrackFilePath_, alarmSecondTrackFilePath_, alarmIntervalMinutes_,
        static_cast<uint8_t>(alarmTrackMode_), alarmTriggeredAt);
    if (!playbackStarted)
    {
        Serial.println("AlarmSystem: unable to start alarm audio playback.");
        if (alarmTrackMode_ == AlarmTrackMode::ShufflePlaylist)
            LOG.log("CRITICAL: Alarm shuffle could not start; no supported audio tracks were found or accessible on the SD card.");
        else
            LOG.log("CRITICAL: Alarm audio could not start; the selected first track could not be opened from the SD card.");
    }

    if (sunriseEnabled_ && !ledConfig.override)
    {
        FastLED.setBrightness(255);
        fill_solid(leds, NUM_LEDS, SUNRISE_COLOR);
        FastLED.show();
    }

    ringing_.store(true, std::memory_order_release);
    ui_queue_alarm_widget_update();

    if (taskHandle_ != NULL)
        xTaskNotifyGive(taskHandle_);
}

// Stops the alarm and clears flags
void AlarmSystem::dismissAlarm()
{
    audioControl.stop();
    audioControl.setVolume(AUDIO_DEFAULT_VOLUME);

    rtc_->clearAlarm(RTC_ALARM_NUM_);
    ringing_.store(false, std::memory_order_release);
    turnOffSunriseLighting_();
    ui_queue_alarm_widget_update();
}

void AlarmSystem::taskRunner_(void *pvParameters)
{
    // Set AlarmSystem instance to this
    AlarmSystem *instance = static_cast<AlarmSystem *>(pvParameters);

    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        const TickType_t rfidPollInterval = pdMS_TO_TICKS(100);
        TickType_t lastWakeTime = xTaskGetTickCount();
        char cardUID[64];

        while (instance->ringing_.load(std::memory_order_acquire))
        {
            rfidControl.poll(cardUID);
            if (cardUID[0] != '\0')
            {
                instance->dismissAlarm();
                break;
            }

            vTaskDelayUntil(&lastWakeTime, rfidPollInterval);
        }
    }
}

// Returns current alarm
AlarmTime AlarmSystem::getAlarm()
{
    return alarm_;
}

// Sets the alarm
bool AlarmSystem::setAlarm(uint8_t hr, uint8_t min, bool enable)
{
    if (hr > 23 || min > 59)
        return false;

    rtc_->clearAlarm(RTC_ALARM_NUM_);
    if (!writeRTCAlarm1(hr, min, enable))
        return false;

    alarm_ = {hr, min, enable};
    if (enable)
    {
        scheduler.setTimestamps("alarm", {alarm_.timestamp()});
        scheduler.setTimestamps("sunrise", sunriseEnabled_
                                               ? std::initializer_list<int16_t>{2460}
                                               : std::initializer_list<int16_t>{});
        turnOffSunriseLighting_();
        updateSunriseLighting_();
    }
    else
    {
        rtc_->disableAlarm(RTC_ALARM_NUM_);
        scheduler.setTimestamps("alarm", {});
        scheduler.setTimestamps("sunrise", {});
        turnOffSunriseLighting_();
    }
    return true;
}

bool AlarmSystem::getSunriseEnabled() const
{
    return sunriseEnabled_;
}

bool AlarmSystem::setSunriseEnabled(bool enabled)
{
    Preferences prefs;
    if (!prefs.begin("alarm", false))
        return false;
    const bool saved = prefs.putBool("sunrise", enabled) > 0;
    prefs.end();
    if (!saved)
        return false;

    sunriseEnabled_ = enabled;
    if (!scheduler.setTimestamps("sunrise", enabled && alarm_.enabled
                                                ? std::initializer_list<int16_t>{2460}
                                                : std::initializer_list<int16_t>{}))
        return false;

    if (enabled)
        updateSunriseLighting_();
    else
        turnOffSunriseLighting_();
    return true;
}

void AlarmSystem::updateSunriseLighting_()
{
    if (!sunriseEnabled_ || !alarm_.enabled || ledConfig.override)
        return;

    DateTime now;
    if (!timekeeper.time(now))
        return;

    const uint16_t nowMinute = static_cast<uint16_t>(now.hour() * 60 + now.minute());
    const uint16_t alarmMinute = static_cast<uint16_t>(alarm_.hour * 60 + alarm_.minute);
    const uint16_t minutesUntilAlarm =
        static_cast<uint16_t>((alarmMinute + 24 * 60 - nowMinute) % (24 * 60));
    if (minutesUntilAlarm > SUNRISE_DURATION_MINUTES_)
        return;

    const uint16_t elapsedMinutes = SUNRISE_DURATION_MINUTES_ - minutesUntilAlarm;
    const uint8_t brightness = elapsedMinutes == 0
                                   ? 1
                                   : static_cast<uint8_t>(
                                         elapsedMinutes * 255 / SUNRISE_DURATION_MINUTES_);
    FastLED.setBrightness(brightness);
    fill_solid(leds, NUM_LEDS, SUNRISE_COLOR);
    FastLED.show();
}

void AlarmSystem::turnOffSunriseLighting_()
{
    if (ledConfig.override)
        return;

    FastLED.setBrightness(255);
    fill_solid(leds, NUM_LEDS, CRGB::Black);
    FastLED.show();
}

// Returns the alarm volume
uint8_t AlarmSystem::getAlarmVolume() const
{
    return alarmVolume_;
}

// Sets the volume of the alarm (0-21)
void AlarmSystem::setAlarmVolume(uint8_t volume)
{
    if (volume > 21)
        return;

    alarmVolume_ = volume;
    Preferences prefs;
    if (prefs.begin("alarm", false))
    {
        prefs.putUChar("volume", volume);
        prefs.end();
    }
}

uint16_t AlarmSystem::getAlarmIntervalMinutes() const
{
    return alarmIntervalMinutes_;
}

AlarmTrackMode AlarmSystem::getAlarmTrackMode() const
{
    return alarmTrackMode_;
}

void AlarmSystem::setAlarmPlaybackSettings(uint16_t intervalMinutes, AlarmTrackMode mode)
{
    if (intervalMinutes > 120 ||
        static_cast<uint8_t>(mode) > static_cast<uint8_t>(AlarmTrackMode::TwoTracks))
        return;

    alarmIntervalMinutes_ = intervalMinutes;
    alarmTrackMode_ = mode;
    Preferences prefs;
    if (prefs.begin("alarm", false))
    {
        prefs.putUShort("intervalMinutes", intervalMinutes);
        prefs.putUChar("playMode", static_cast<uint8_t>(mode));
        prefs.end();
    }
}

const char *AlarmSystem::getAlarmTrackFilePath() const
{
    return alarmTrackFilePath_;
}

bool AlarmSystem::setAlarmTrackFilePath(const char *path)
{
    if (!isValidSdPath(path))
        return false;

    if (path == nullptr || path[0] == '\0')
        return false;

    const size_t len = strlen(path);
    if (len >= sizeof(alarmTrackFilePath_))
        return false;

    char trackPath[sizeof(alarmTrackFilePath_)];
    strncpy(trackPath, path, sizeof(trackPath) - 1);
    trackPath[sizeof(trackPath) - 1] = '\0';
    Preferences prefs;
    if (!prefs.begin("alarm", false))
        return false;
    const bool saved = prefs.putString("track", trackPath) > 0;
    prefs.end();
    if (!saved)
        return false;
    std::strncpy(alarmTrackFilePath_, trackPath, sizeof(alarmTrackFilePath_) - 1);
    alarmTrackFilePath_[sizeof(alarmTrackFilePath_) - 1] = '\0';
    return true;
}

const char *AlarmSystem::getAlarmSecondTrackFilePath() const
{
    return alarmSecondTrackFilePath_;
}

bool AlarmSystem::setAlarmSecondTrackFilePath(const char *path)
{
    if (path == nullptr || path[0] == '\0' || !isValidSdPath(path))
        return false;

    const size_t len = std::strlen(path);
    if (len >= sizeof(alarmSecondTrackFilePath_))
        return false;

    char trackPath[sizeof(alarmSecondTrackFilePath_)];
    std::strncpy(trackPath, path, sizeof(trackPath) - 1);
    trackPath[sizeof(trackPath) - 1] = '\0';

    Preferences prefs;
    if (!prefs.begin("alarm", false))
        return false;
    const bool saved = prefs.putString("track2", trackPath) > 0;
    prefs.end();
    if (!saved)
        return false;

    std::strncpy(alarmSecondTrackFilePath_, trackPath, sizeof(alarmSecondTrackFilePath_) - 1);
    alarmSecondTrackFilePath_[sizeof(alarmSecondTrackFilePath_) - 1] = '\0';
    return true;
}

// Returns if the alarm is ringing
bool AlarmSystem::ringing()
{
    return ringing_.load(std::memory_order_acquire);
}

// Read DS3231 alarm register to determine whether hardware alarm is enabled
bool AlarmSystem::isRTCAlarmEnabled_(uint8_t alarmNumber)
{
    Wire.beginTransmission(DS3231_ADDRESS);
    Wire.write(DS3231_CONTROL);
    Wire.endTransmission(false);
    Wire.requestFrom(DS3231_ADDRESS, 1);
    uint8_t ctrl = Wire.available() ? Wire.read() : 0;
    if (alarmNumber == 1)
        return ctrl & 0x01; // Bit 0: Alarm 1 enabled
    else if (alarmNumber == 2)
        return ctrl & 0x02; // Bit 0: Alarm 2 enabled
    else
        return false;
}