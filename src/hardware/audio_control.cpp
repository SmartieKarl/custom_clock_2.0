#include "audio_control.h"
#include "Arduino.h"
#include "Audio.h"
#include "WiFi.h"
#include "config.h"
#include "log.h"
#include <Preferences.h>
#include <SD.h>
#include <atomic>
#include <cstring>
#include <strings.h>

AudioTaskControl audioControl; // Global shared instance

namespace
{
std::atomic<bool> audioFileFinished{false};

enum : uint8_t
{
    SET_VOLUME,
    GET_VOLUME,
    CONNECTTOHOST,
    CONNECTTOSD,
    PAUSE_RESUME,
    STOP_SONG,
    START_ALARM_PLAYBACK,
};

bool isSupportedAudioFile(const char *path)
{
    const char *extension = std::strrchr(path, '.');
    return extension != nullptr &&
           (strcasecmp(extension, ".mp3") == 0 ||
            strcasecmp(extension, ".aac") == 0 ||
            strcasecmp(extension, ".wav") == 0 ||
            strcasecmp(extension, ".m4a") == 0 ||
            strcasecmp(extension, ".flac") == 0);
}
}

// Implementation
AudioTaskControl::AudioTaskControl()
    : audioSetQueue_(NULL), audioGetQueue_(NULL), taskHandle_(NULL),
      volume_(AUDIO_DEFAULT_VOLUME), audio_(),
      alarmPlaybackMode_(AlarmPlaybackMode::None), firstAlarmTrackPath_{},
      secondAlarmTrackPath_{}, currentAlarmTrackPath_{},
      alarmPlaylist_{}, alarmPlaylistCount_(0), alarmPlaylistIndex_(0),
      alarmTrackPlaying_(false), alarmIntervalMs_(0), alarmDeadline_(0)
{
}

void AudioTaskControl::createQueues()
{
    audioSetQueue_ = xQueueCreate(10, sizeof(audioMessage));
    audioGetQueue_ = xQueueCreate(10, sizeof(audioMessage));
}

void AudioTaskControl::begin(uint8_t core, UBaseType_t priority)
{
    Preferences prefs;
    if (prefs.begin("audio", true))
    {
        volume_ = prefs.getUChar("volume", AUDIO_DEFAULT_VOLUME);
        if (volume_ > 21)
            volume_ = AUDIO_DEFAULT_VOLUME;
        prefs.end();
    }

    xTaskCreatePinnedToCore(taskTrampoline, "audioplay", 5000, this,
                            priority | portPRIVILEGE_BIT, &taskHandle_, core);
}

void AudioTaskControl::taskTrampoline(void *arg)
{
    static_cast<AudioTaskControl *>(arg)->taskLoop();
}

void AudioTaskControl::taskLoop()
{
    createQueues();
    if (!audioSetQueue_ || !audioGetQueue_)
    {
        log_e("queues are not initialized");
        while (true)
            ; // endless loop
    }

    audioMessage rxMsg, txMsg;

    audio_.setPinout(Pins::AMP_BCLK, Pins::AMP_LRC, Pins::AMP_DIN);

    audio_.setBufsize(0, 65536); // 64kb/buffer in psram, ~2s playback
    audio_.setVolume(volume_);

    while (true)
    {
        if (xQueueReceive(audioSetQueue_, &rxMsg, 1) == pdPASS)
        {
            txMsg = {};
            if (rxMsg.cmd == 0)
            { // SET_VOLUME
                txMsg.cmd = rxMsg.cmd;
                audio_.setVolume(rxMsg.value);
                txMsg.ret = 1;
                xQueueSend(audioGetQueue_, &txMsg, portMAX_DELAY);
            }
            else if (rxMsg.cmd == 2)
            { // CONNECTTOHOST
                alarmPlaybackMode_ = AlarmPlaybackMode::None;
                alarmTrackPlaying_ = false;
                alarmIntervalMs_ = 0;
                alarmDeadline_ = 0;
                txMsg.cmd = rxMsg.cmd;
                txMsg.ret = audio_.connecttohost(rxMsg.txt);
                xQueueSend(audioGetQueue_, &txMsg, portMAX_DELAY);
            }
            else if (rxMsg.cmd == 3)
            { // CONNECTTOSD
                alarmPlaybackMode_ = AlarmPlaybackMode::None;
                alarmTrackPlaying_ = false;
                alarmIntervalMs_ = 0;
                alarmDeadline_ = 0;
                txMsg.cmd = rxMsg.cmd;
                txMsg.ret = audio_.connecttoSD(rxMsg.txt);
                xQueueSend(audioGetQueue_, &txMsg, portMAX_DELAY);
            }
            else if (rxMsg.cmd == 1)
            { // GET_VOLUME
                txMsg.cmd = rxMsg.cmd;
                txMsg.ret = audio_.getVolume();
                xQueueSend(audioGetQueue_, &txMsg, portMAX_DELAY);
            }
            else if (rxMsg.cmd == PAUSE_RESUME)
            {
                txMsg.cmd = rxMsg.cmd;
                txMsg.ret = audio_.pauseResume();
                xQueueSend(audioGetQueue_, &txMsg, portMAX_DELAY);
            }
            else if (rxMsg.cmd == STOP_SONG)
            {
                alarmPlaybackMode_ = AlarmPlaybackMode::None;
                alarmPlaylistCount_ = 0;
                alarmTrackPlaying_ = false;
                alarmIntervalMs_ = 0;
                alarmDeadline_ = 0;
                alarmPlaylistIndex_ = 0;
                audioFileFinished.store(false, std::memory_order_release);
                txMsg.cmd = rxMsg.cmd;
                txMsg.ret = audio_.stopSong();
                audioFileFinished.store(false, std::memory_order_release);
                xQueueSend(audioGetQueue_, &txMsg, portMAX_DELAY);
            }
            else if (rxMsg.cmd == START_ALARM_PLAYBACK)
            {
                audioFileFinished.store(false, std::memory_order_release);
                alarmTrackPlaying_ = false;
                alarmIntervalMs_ = 0;
                alarmDeadline_ = 0;
                std::snprintf(firstAlarmTrackPath_, sizeof(firstAlarmTrackPath_), "%s",
                              rxMsg.txt != nullptr ? rxMsg.txt : "");
                std::snprintf(secondAlarmTrackPath_, sizeof(secondAlarmTrackPath_), "%s",
                              rxMsg.txt2 != nullptr ? rxMsg.txt2 : "");
                alarmPlaylistCount_ = 0;
                alarmPlaylistIndex_ = 0;
                alarmPlaybackMode_ = rxMsg.auxiliary <= 2
                    ? static_cast<AlarmPlaybackMode>(rxMsg.auxiliary + 1)
                    : AlarmPlaybackMode::None;
                alarmIntervalMs_ = rxMsg.value * 60UL * 1000UL;
                alarmDeadline_ = rxMsg.startTime + alarmIntervalMs_;
                const char *initialTrack = firstAlarmTrackPath_;
                if (alarmPlaybackMode_ == AlarmPlaybackMode::ShufflePlaylist)
                {
                    if (!collectAlarmTracks_("/", 0))
                    {
                        Serial.println("AudioTaskControl: no audio files available for alarm shuffle.");
                        alarmPlaybackMode_ = AlarmPlaybackMode::None;
                        txMsg.ret = 0;
                    }
                    else
                    {
                        shuffleAlarmPlaylist_(nullptr);
                        initialTrack = alarmPlaylist_[0];
                        alarmPlaylistIndex_ = 1;
                    }
                }
                if (alarmPlaybackMode_ != AlarmPlaybackMode::None)
                {
                    txMsg.ret = audio_.connecttoSD(initialTrack);
                    if (txMsg.ret != 0)
                    {
                        std::snprintf(currentAlarmTrackPath_, sizeof(currentAlarmTrackPath_), "%s",
                                      initialTrack);
                        alarmTrackPlaying_ = true;
                    }
                }
                if (txMsg.ret == 0)
                {
                    alarmPlaybackMode_ = AlarmPlaybackMode::None;
                    alarmPlaylistCount_ = 0;
                    alarmIntervalMs_ = 0;
                }
                txMsg.cmd = rxMsg.cmd;
                xQueueSend(audioGetQueue_, &txMsg, portMAX_DELAY);
            }
            else
            {
                log_i("error");
            }
        }
        audio_.loop();

        if (audioFileFinished.exchange(false, std::memory_order_acq_rel))
        {
            if (alarmPlaybackMode_ != AlarmPlaybackMode::None)
            {
                alarmTrackPlaying_ = false;
                if ((alarmIntervalMs_ == 0 || alarmIntervalReached_(millis())) &&
                    !startNextAlarmTrack_())
                {
                    alarmPlaybackMode_ = AlarmPlaybackMode::None;
                    alarmIntervalMs_ = 0;
                }
                continue;
            }
        }

        if (alarmPlaybackMode_ != AlarmPlaybackMode::None &&
            alarmIntervalMs_ != 0 && !alarmTrackPlaying_ &&
            alarmIntervalReached_(millis()) && !startNextAlarmTrack_())
        {
            alarmPlaybackMode_ = AlarmPlaybackMode::None;
            alarmIntervalMs_ = 0;
        }
    }
}

bool AudioTaskControl::collectAlarmTracks_(const char *directory, uint8_t depth)
{
    if (depth > 8 || alarmPlaylistCount_ >= MAX_ALARM_TRACKS)
        return alarmPlaylistCount_ != 0;

    File dir = SD.open(directory);
    if (!dir || !dir.isDirectory())
    {
        if (dir)
            dir.close();
        return false;
    }

    while (alarmPlaylistCount_ < MAX_ALARM_TRACKS)
    {
        File entry = dir.openNextFile();
        if (!entry)
            break;

        char path[ALARM_TRACK_PATH_SIZE];
        const char *name = entry.name();
        const bool atRoot = std::strcmp(directory, "/") == 0;
        const int length = std::snprintf(path, sizeof(path), "%s%s%s",
                                         directory, atRoot ? "" : "/", name);
        const bool isDirectory = entry.isDirectory();
        entry.close();
        if (length <= 0 || static_cast<size_t>(length) >= sizeof(path))
            continue;

        if (isDirectory)
            collectAlarmTracks_(path, static_cast<uint8_t>(depth + 1));
        else if (isSupportedAudioFile(path))
        {
            std::strncpy(alarmPlaylist_[alarmPlaylistCount_], path,
                         sizeof(alarmPlaylist_[alarmPlaylistCount_]) - 1);
            alarmPlaylist_[alarmPlaylistCount_][sizeof(alarmPlaylist_[alarmPlaylistCount_]) - 1] = '\0';
            ++alarmPlaylistCount_;
        }
    }
    dir.close();
    return alarmPlaylistCount_ != 0;
}

void AudioTaskControl::shuffleAlarmPlaylist_(const char *avoidFirst)
{
    for (size_t i = alarmPlaylistCount_; i > 1; --i)
    {
        const size_t j = esp_random() % i;
        char temporary[ALARM_TRACK_PATH_SIZE];
        std::strcpy(temporary, alarmPlaylist_[i - 1]);
        std::strcpy(alarmPlaylist_[i - 1], alarmPlaylist_[j]);
        std::strcpy(alarmPlaylist_[j], temporary);
    }

    if (avoidFirst != nullptr && alarmPlaylistCount_ > 1 &&
        std::strcmp(alarmPlaylist_[0], avoidFirst) == 0)
    {
        const size_t other = 1 + (esp_random() % (alarmPlaylistCount_ - 1));
        char temporary[ALARM_TRACK_PATH_SIZE];
        std::strcpy(temporary, alarmPlaylist_[0]);
        std::strcpy(alarmPlaylist_[0], alarmPlaylist_[other]);
        std::strcpy(alarmPlaylist_[other], temporary);
    }
}

bool AudioTaskControl::alarmIntervalReached_(uint32_t now) const
{
    return static_cast<uint32_t>(now - alarmDeadline_) < 0x80000000UL;
}

bool AudioTaskControl::startNextAlarmTrack_()
{
    const char *nextTrack = firstAlarmTrackPath_;
    if (alarmPlaybackMode_ == AlarmPlaybackMode::TwoTracks)
    {
        nextTrack = secondAlarmTrackPath_;
    }
    else if (alarmPlaybackMode_ == AlarmPlaybackMode::ShufflePlaylist)
    {
        if (alarmPlaylistCount_ == 0)
        {
            Serial.println("AudioTaskControl: alarm shuffle playlist is empty.");
            LOG.log("CRITICAL: Alarm shuffle stopped; the SD audio playlist is empty.");
            return false;
        }

        if (alarmPlaylistIndex_ >= alarmPlaylistCount_)
        {
            shuffleAlarmPlaylist_(currentAlarmTrackPath_);
            alarmPlaylistIndex_ = 0;
        }
        nextTrack = alarmPlaylist_[alarmPlaylistIndex_++];
    }

    char nextTrackPath[ALARM_TRACK_PATH_SIZE];
    std::snprintf(nextTrackPath, sizeof(nextTrackPath), "%s", nextTrack);
    if (!audio_.connecttoSD(nextTrackPath))
    {
        Serial.printf("AudioTaskControl: unable to start alarm track %s.\n", nextTrackPath);
        LOG.log("CRITICAL: Alarm playback stopped; unable to start the next selected audio track.");
        return false;
    }

    std::snprintf(currentAlarmTrackPath_, sizeof(currentAlarmTrackPath_), "%s", nextTrackPath);
    alarmTrackPlaying_ = true;
    if (alarmIntervalMs_ != 0)
        alarmDeadline_ = millis() + alarmIntervalMs_;
    return true;
}

AudioTaskControl::audioMessage AudioTaskControl::transmitReceive(audioMessage msg)
{
    audioMessage recv;
    xQueueSend(audioSetQueue_, &msg, portMAX_DELAY);
    if (xQueueReceive(audioGetQueue_, &recv, portMAX_DELAY) == pdPASS)
    {
        if (msg.cmd != recv.cmd)
        {
            log_e("wrong reply from message queue");
        }
    }
    return recv;
}

void AudioTaskControl::setVolume(uint8_t vol)
{
    if (vol > 21)
        return;

    volume_ = vol;
    Preferences prefs;
    if (prefs.begin("audio", false))
    {
        prefs.putUChar("volume", vol);
        prefs.end();
    }

    audioMessage m{};
    m.cmd = 0; // SET_VOLUME
    m.value = vol;
    transmitReceive(m);
}

uint8_t AudioTaskControl::getVolume()
{
    audioMessage m{};
    m.cmd = 1; // GET_VOLUME
    audioMessage r = transmitReceive(m);
    return static_cast<uint8_t>(r.ret);
}

bool AudioTaskControl::connectToHost(const char *host)
{
    audioMessage m{};
    m.cmd = 2; // CONNECTTOHOST
    m.txt = host;
    audioMessage r = transmitReceive(m);
    return r.ret;
}

bool AudioTaskControl::connectToSD(const char *filename)
{
    audioMessage m{};
    m.cmd = 3; // CONNECTTOSD
    m.txt = filename;
    audioMessage r = transmitReceive(m);
    return r.ret;
}

bool AudioTaskControl::startAlarmPlayback(const char *firstTrack, const char *secondTrack,
                                          uint16_t intervalMinutes, uint8_t mode,
                                          uint32_t alarmTriggeredAt)
{
    if (firstTrack == nullptr || std::strlen(firstTrack) >= ALARM_TRACK_PATH_SIZE ||
        (secondTrack != nullptr && std::strlen(secondTrack) >= ALARM_TRACK_PATH_SIZE) ||
        intervalMinutes > 120 || mode > 2 ||
        (mode == 2 && (secondTrack == nullptr || secondTrack[0] == '\0')))
        return false;

    audioMessage m{};
    m.cmd = START_ALARM_PLAYBACK;
    m.txt = firstTrack;
    m.txt2 = secondTrack;
    m.value = intervalMinutes;
    m.auxiliary = mode;
    m.startTime = alarmTriggeredAt;
    audioMessage r = transmitReceive(m);
    return r.ret != 0;
}

bool AudioTaskControl::pause()
{
    audioMessage m{};
    m.cmd = 4; // PAUSE_RESUME
    audioMessage r = transmitReceive(m);
    return r.ret;
}

uint32_t AudioTaskControl::stop()
{
    audioMessage m{};
    m.cmd = 5; // STOP_SONG
    audioMessage r = transmitReceive(m);
    return r.ret;
}

void audio_eof_mp3(const char *filename)
{
    (void)filename;
    audioFileFinished.store(true, std::memory_order_release);
}