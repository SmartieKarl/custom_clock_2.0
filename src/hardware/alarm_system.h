#pragma once

#include "config.h"
#include "timekeeper.h"
#include <RTClib.h>
#include <atomic>
#include <stdint.h>

// alarm_system.h
// Central alarm control system

#define DEFAULT_ALARM_TRACK_FILE_PATH "/default.mp3"
struct AlarmTime
{
    uint8_t hour;
    uint8_t minute;
    bool enabled;
    int16_t timestamp() { return (hour * 100) + minute; }
};

enum class AlarmTrackMode : uint8_t
{
    SelectedTrack,
    ShufflePlaylist,
    TwoTracks
};

class AlarmSystem
{
  public:
    AlarmSystem();

    bool begin(RTC_DS3231 &rtc);

    void triggerAlarm();
    void dismissAlarm();

    AlarmTime getAlarm();
    bool setAlarm(uint8_t hr, uint8_t min, bool enable);
    bool getSunriseEnabled() const;
    bool setSunriseEnabled(bool enabled);

    uint8_t getAlarmVolume() const;
    void setAlarmVolume(uint8_t volume);
    uint16_t getAlarmIntervalMinutes() const;
    AlarmTrackMode getAlarmTrackMode() const;
    void setAlarmPlaybackSettings(uint16_t intervalMinutes, AlarmTrackMode mode);

    const char *getAlarmTrackFilePath() const;
    bool setAlarmTrackFilePath(const char *path);
    const char *getAlarmSecondTrackFilePath() const;
    bool setAlarmSecondTrackFilePath(const char *path);

    bool ringing();

  private:
    static constexpr uint8_t RTC_ALARM_NUM_ = 1; // RTC has 2 hardware alarms, use only one
    static constexpr uint16_t SUNRISE_DURATION_MINUTES_ = 30;
    RTC_DS3231 *rtc_;

    std::atomic<bool> ringing_;
    AlarmTime alarm_;
    bool sunriseEnabled_ = false;

    uint8_t alarmVolume_ = 15;
    uint16_t alarmIntervalMinutes_ = 0;
    AlarmTrackMode alarmTrackMode_ = AlarmTrackMode::SelectedTrack;
    char alarmTrackFilePath_[128] = DEFAULT_ALARM_TRACK_FILE_PATH;
    char alarmSecondTrackFilePath_[128] = {};

    TaskHandle_t taskHandle_;

    static void taskRunner_(void *pvParameters);
    void updateSunriseLighting_();
    void turnOffSunriseLighting_();
    bool isRTCAlarmEnabled_(uint8_t alarmNumber = RTC_ALARM_NUM_);
    bool isValidAlarmTrackPath_(const char *path) const;
};

extern AlarmSystem alarmSystem; // Universal AlarmSystem