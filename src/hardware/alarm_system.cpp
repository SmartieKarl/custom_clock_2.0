#include "alarm_system.h"
#include "config.h"
#include <Wire.h>

#include "audio_control.h"
#include "rfid_control.h"
#include "scheduler.h"
#include "timekeeper.h"
#include "ui_clock.h"
#include "utils.h"

AlarmSystem alarmSystem; // Global shared instance

#define DS3231_ADDRESS 0x68
#define DS3231_CONTROL 0x0E
#define DS3231_ALARM1 0x07

namespace
{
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

        // Power loss safety to re-trigger alarm
        if (rtc_->alarmFired(RTC_ALARM_NUM_))
            triggerAlarm();
    }
    else
    {
        scheduler.setTimestamps("alarm", {});
        rtc_->clearAlarm(RTC_ALARM_NUM_);
    }

    return true;
}

// Sets off the alarm and notifies the alarm task to run
void AlarmSystem::triggerAlarm()
{
    // Play alarm track
    audioControl.setVolume(alarmVolume_);
    audioControl.connectToSD(alarmTrackFilePath_);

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
    ui_queue_alarm_widget_update();
}

void AlarmSystem::taskRunner_(void *pvParameters)
{
    // Set AlarmSystem instance to this
    AlarmSystem *instance = static_cast<AlarmSystem *>(pvParameters);

    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        uint16_t lastRfidCheck = 0;
        const uint16_t rfidPollInterval = 100; // ms
        char cardUID[64];

        while (instance->ringing_.load(std::memory_order_acquire))
        {
            if (millis() - lastRfidCheck >= rfidPollInterval)
            {
                lastRfidCheck = millis();
                rfidControl.poll(cardUID);
                if (cardUID[0] != '\0')
                {
                    instance->dismissAlarm();
                    break;
                }
            }
        }
    }
}

// Returns current alarm
AlarmTime AlarmSystem::getAlarm()
{
    return alarm_;
}

// Sets the alarm
void AlarmSystem::setAlarm(uint8_t hr, uint8_t min, bool enable)
{
    rtc_->clearAlarm(RTC_ALARM_NUM_);
    if (!writeRTCAlarm1(hr, min, enable))
        return;

    alarm_ = {hr, min, enable};
    if (enable)
    {
        scheduler.setTimestamps("alarm", {alarm_.timestamp()});
    }
    else
    {
        rtc_->disableAlarm(RTC_ALARM_NUM_);
        scheduler.setTimestamps("alarm", {});
    }
}

// Returns the alarm volume
uint8_t AlarmSystem::getAlarmVolume() const
{
    return alarmVolume_;
}

// Sets the volume of the alarm (0-21)
void AlarmSystem::setAlarmVolume(uint8_t volume)
{
    if (!(volume < 0 || volume > 21))
        alarmVolume_ = volume;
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

    strncpy(alarmTrackFilePath_, path, sizeof(alarmTrackFilePath_) - 1);
    alarmTrackFilePath_[sizeof(alarmTrackFilePath_) - 1] = '\0';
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