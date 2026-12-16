#pragma once

#include "Audio.h"
#include <Arduino.h>
#include <stdint.h>

// audio_control.h
// Task control layer to enable use of the ESP32_audioI2S library as a seperate, free-running task.

constexpr uint8_t AUDIO_DEFAULT_VOLUME = 15; // 0-21

class AudioTaskControl
{
  public:
    struct audioMessage
    {
        uint8_t cmd;
        const char *txt;
        const char *txt2;
        uint32_t value;
        uint32_t auxiliary;
        uint32_t startTime;
        uint32_t ret;
    };

    AudioTaskControl();
    void begin(uint8_t core = 0, UBaseType_t priority = 2);

    void setVolume(uint8_t vol);
    uint8_t getVolume();
    bool connectToHost(const char *host);
    bool connectToSD(const char *filename);
    bool startAlarmPlayback(const char *firstTrack, const char *secondTrack,
                            uint16_t intervalMinutes, uint8_t mode,
                            uint32_t alarmTriggeredAt);
    bool pause();
    uint32_t stop();

  private:
    void createQueues();
    void taskLoop();
    static void taskTrampoline(void *arg);
    audioMessage transmitReceive(audioMessage msg);

    QueueHandle_t audioSetQueue_;
    QueueHandle_t audioGetQueue_;
    TaskHandle_t taskHandle_;
    uint8_t volume_;
    Audio audio_;
    static constexpr size_t ALARM_TRACK_PATH_SIZE = 128;
    static constexpr size_t MAX_ALARM_TRACKS = 64;
    enum class AlarmPlaybackMode : uint8_t
    {
        None,
        SelectedTrack,
        ShufflePlaylist,
        TwoTracks
    };
    AlarmPlaybackMode alarmPlaybackMode_;
    char firstAlarmTrackPath_[ALARM_TRACK_PATH_SIZE];
    char secondAlarmTrackPath_[ALARM_TRACK_PATH_SIZE];
    char currentAlarmTrackPath_[ALARM_TRACK_PATH_SIZE];
    char alarmPlaylist_[MAX_ALARM_TRACKS][ALARM_TRACK_PATH_SIZE];
    size_t alarmPlaylistCount_;
    size_t alarmPlaylistIndex_;
    bool alarmTrackPlaying_;
    uint32_t alarmIntervalMs_;
    uint32_t alarmDeadline_;

    bool collectAlarmTracks_(const char *directory, uint8_t depth);
    void shuffleAlarmPlaylist_(const char *avoidFirst);
    bool startNextAlarmTrack_();
    bool alarmIntervalReached_(uint32_t now) const;
};

extern AudioTaskControl audioControl; // Universal AudioTaskControl