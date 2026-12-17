#include "ui_settings_pages.h"

#include "alarm_system.h"
#include "audio_control.h"
#include "blynk_client.h"
#include "network_manager.h"
#include "scheduler.h"
#include "time_sync.h"
#include "timekeeper.h"
#include "ui.h"
#include "weather_sync.h"

#include <Preferences.h>
#include <SD.h>
#include <cstdio>
#include <cstring>
#include <strings.h>

namespace
{
lv_obj_t *timePage = nullptr;
lv_obj_t *alarmPage = nullptr;
lv_obj_t *alarmContent = nullptr;
lv_obj_t *audioPage = nullptr;
lv_obj_t *ledPage = nullptr;
lv_obj_t *networkPage = nullptr;
lv_obj_t *networkScanPage = nullptr;
lv_obj_t *filesPage = nullptr;

lv_obj_t *timeFields[5] = {};
lv_obj_t *alarmFields[2] = {};
lv_obj_t *alarmEnabledSwitch = nullptr;
lv_obj_t *alarmIntervalLabel = nullptr;
lv_obj_t *alarmIntervalButtons[2] = {};
lv_obj_t *alarmModeButtons[3] = {};
lv_obj_t *alarmSecondTrackRow = nullptr;
lv_obj_t *alarmSecondTrackLabel = nullptr;
lv_obj_t *alarmVolumeSlider = nullptr;
lv_obj_t *alarmVolumeLabel = nullptr;
lv_obj_t *alarmTrackLabel = nullptr;
lv_obj_t *alarmStatusLabel = nullptr;
lv_obj_t *timeStatusLabel = nullptr;
lv_obj_t *audioVolumeSlider = nullptr;
lv_obj_t *audioVolumeLabel = nullptr;
lv_obj_t *sunriseEnabledSwitch = nullptr;
lv_obj_t *ledStatusLabel = nullptr;
lv_obj_t *networkSsid = nullptr;
lv_obj_t *networkPassword = nullptr;
lv_obj_t *networkKeyboard = nullptr;
lv_obj_t *networkStatusLabel = nullptr;
lv_obj_t *networkScanStatusLabel = nullptr;
lv_obj_t *networkScanList = nullptr;
lv_obj_t *wifiEnabledSwitch = nullptr;
lv_obj_t *wifiPersistentSwitch = nullptr;
lv_obj_t *timeSyncSwitch = nullptr;
lv_obj_t *weatherSyncSwitch = nullptr;
lv_obj_t *filesList = nullptr;
lv_timer_t *networkScanTimer = nullptr;
WiFiNetworkInfo networkScanResults[24] = {};
size_t networkScanResultCount = 0;
bool networkScanWaitingForWiFi = false;
uint8_t networkScanStartAttempts = 0;
bool filesSelectingAlarmTrack = false;
bool filesSelectingAlarmSecondTrack = false;
bool filesAudioOnly = false;
uint16_t alarmIntervalMinutesValue = 0;
AlarmTrackMode alarmTrackModeValue = AlarmTrackMode::SelectedTrack;

void selectFile(lv_event_t *event);
void initFilesPage();
void openAlarmTrackPicker(lv_event_t *event);
void openAlarmSecondTrackPicker(lv_event_t *event);
void updateAlarmModeButtons();
void openNetworkScanPage(lv_event_t *event);
void scanForNetworks(lv_event_t *event);
void pollNetworkScan(lv_timer_t *timer);
void selectNetwork(lv_event_t *event);

lv_obj_t *makeLabel(lv_obj_t *parent, const char *text, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_pos(label, x, y);
    return label;
}

lv_obj_t *makeButton(lv_obj_t *parent, const char *text, lv_coord_t x, lv_coord_t y,
                     lv_coord_t width, lv_coord_t height, lv_event_cb_t callback)
{
    lv_obj_t *button = lv_btn_create(parent);
    lv_obj_set_size(button, width, height);
    lv_obj_set_pos(button, x, y);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, nullptr);
    return button;
}

lv_obj_t *makePage(const char *title, lv_event_cb_t backCallback = nullptr)
{
    lv_obj_t *page = lv_obj_create(nullptr);
    lv_obj_clear_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(page, lv_color_hex(0x15171A), LV_PART_MAIN);
    makeLabel(page, title, 76, 15);
    if (backCallback == nullptr)
        backCallback = [](lv_event_t *) {
            _ui_screen_change(&ui_settings, LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, &ui_settings_screen_init);
        };
    makeButton(page, "<", 10, 10, 52, 42, backCallback);
    return page;
}

lv_obj_t *makeRoller(lv_obj_t *parent, int start, int end, int value,
                     lv_coord_t x, lv_coord_t y, lv_coord_t width)
{
    char options[520] = {};
    size_t used = 0;
    for (int item = start; item <= end; ++item)
    {
        const int written = std::snprintf(options + used, sizeof(options) - used,
                                          item == end ? "%s%d" : "%s%d\n",
                                          item < 10 ? "0" : "", item);
        if (written <= 0 || static_cast<size_t>(written) >= sizeof(options) - used)
            break;
        used += static_cast<size_t>(written);
    }

    lv_obj_t *roller = lv_roller_create(parent);
    lv_roller_set_options(roller, options, LV_ROLLER_MODE_NORMAL);
    lv_roller_set_visible_row_count(roller, 3);
    lv_roller_set_selected(roller, value - start, LV_ANIM_OFF);
    lv_obj_set_size(roller, width, 100);
    lv_obj_set_pos(roller, x, y);
    return roller;
}

void openSettings()
{
    _ui_screen_change(&ui_settings, LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, &ui_settings_screen_init);
}

void refreshTimePage()
{
    if (timePage == nullptr)
        return;
    DateTime now;
    if (!timekeeper.time(now))
        return;
    const int values[] = {now.year() - 2000, now.month() - 1, now.day() - 1,
                          now.hour(), now.minute()};
    for (size_t i = 0; i < 5; ++i)
        lv_roller_set_selected(timeFields[i], values[i], LV_ANIM_OFF);
}

void saveTime(lv_event_t *)
{
    const int year = lv_roller_get_selected(timeFields[0]) + 2000;
    const int month = lv_roller_get_selected(timeFields[1]) + 1;
    const int day = lv_roller_get_selected(timeFields[2]) + 1;
    const int hour = lv_roller_get_selected(timeFields[3]);
    const int minute = lv_roller_get_selected(timeFields[4]);
    static const uint8_t daysInMonth[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leapYear = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    const uint8_t maxDay = month == 2 && leapYear ? 29 : daysInMonth[month - 1];
    if (day < 1 || day > maxDay)
    {
        lv_label_set_text(timeStatusLabel, "Invalid date.");
        return;
    }

    if (timekeeper.setTime(DateTime(year, month, day, hour, minute, 0)))
        openSettings();
    else
        lv_label_set_text(timeStatusLabel, "Unable to update RTC time.");
}

void refreshAlarmPage()
{
    if (alarmPage == nullptr)
        return;
    const AlarmTime alarm = alarmSystem.getAlarm();
    lv_roller_set_selected(alarmFields[0], alarm.hour, LV_ANIM_OFF);
    lv_roller_set_selected(alarmFields[1], alarm.minute, LV_ANIM_OFF);
    if (alarm.enabled)
        lv_obj_add_state(alarmEnabledSwitch, LV_STATE_CHECKED);
    else
        lv_obj_clear_state(alarmEnabledSwitch, LV_STATE_CHECKED);
    alarmIntervalMinutesValue = alarmSystem.getAlarmIntervalMinutes();
    alarmTrackModeValue = alarmSystem.getAlarmTrackMode();
    lv_label_set_text_fmt(alarmIntervalLabel, "%u", alarmIntervalMinutesValue);
    updateAlarmModeButtons();
    const uint8_t volume = alarmSystem.getAlarmVolume();
    lv_slider_set_value(alarmVolumeSlider, volume, LV_ANIM_OFF);
    lv_label_set_text_fmt(alarmVolumeLabel, "%u/21", static_cast<unsigned>(volume));
    lv_label_set_text_fmt(alarmTrackLabel, "Track: %s", alarmSystem.getAlarmTrackFilePath());
    lv_label_set_text_fmt(alarmSecondTrackLabel, "%s",
                          alarmSystem.getAlarmSecondTrackFilePath()[0] != '\0'
                              ? alarmSystem.getAlarmSecondTrackFilePath()
                              : "No second track selected");
    if (alarmTrackModeValue == AlarmTrackMode::TwoTracks)
        lv_obj_clear_flag(alarmSecondTrackRow, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(alarmSecondTrackRow, LV_OBJ_FLAG_HIDDEN);
}

void saveAlarm(lv_event_t *)
{
    if (alarmTrackModeValue == AlarmTrackMode::TwoTracks &&
        alarmSystem.getAlarmSecondTrackFilePath()[0] == '\0')
    {
        lv_label_set_text(alarmStatusLabel, "Choose a second track for Two tracks mode.");
        return;
    }

    if (!alarmSystem.setAlarm(
        static_cast<uint8_t>(lv_roller_get_selected(alarmFields[0])),
        static_cast<uint8_t>(lv_roller_get_selected(alarmFields[1])),
        lv_obj_has_state(alarmEnabledSwitch, LV_STATE_CHECKED)))
    {
        lv_label_set_text(alarmStatusLabel, "Unable to save alarm to RTC.");
        return;
    }
    alarmSystem.setAlarmVolume(static_cast<uint8_t>(lv_slider_get_value(alarmVolumeSlider)));
    alarmSystem.setAlarmPlaybackSettings(alarmIntervalMinutesValue, alarmTrackModeValue);
    openSettings();
}

void adjustAlarmIntervalMinutes(lv_event_t *event)
{
    const intptr_t delta = lv_event_get_target(event) == alarmIntervalButtons[0] ? -1 : 1;
    if ((delta < 0 && alarmIntervalMinutesValue > 0) ||
        (delta > 0 && alarmIntervalMinutesValue < 120))
        alarmIntervalMinutesValue = static_cast<uint16_t>(alarmIntervalMinutesValue + delta);
    lv_label_set_text_fmt(alarmIntervalLabel, "%u", alarmIntervalMinutesValue);
}

void selectAlarmTrackMode(lv_event_t *event)
{
    const lv_obj_t *target = lv_event_get_target(event);
    for (size_t i = 0; i < 3; ++i)
    {
        const bool selected = alarmModeButtons[i] == target;
        if (selected)
            alarmTrackModeValue = static_cast<AlarmTrackMode>(i);
        if (selected)
            lv_obj_add_state(alarmModeButtons[i], LV_STATE_CHECKED);
        else
            lv_obj_clear_state(alarmModeButtons[i], LV_STATE_CHECKED);
    }
    if (alarmTrackModeValue == AlarmTrackMode::TwoTracks)
        lv_obj_clear_flag(alarmSecondTrackRow, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(alarmSecondTrackRow, LV_OBJ_FLAG_HIDDEN);
}

void updateAlarmModeButtons()
{
    for (size_t i = 0; i < 3; ++i)
    {
        if (static_cast<size_t>(alarmTrackModeValue) == i)
            lv_obj_add_state(alarmModeButtons[i], LV_STATE_CHECKED);
        else
            lv_obj_clear_state(alarmModeButtons[i], LV_STATE_CHECKED);
    }
}

void updateAlarmVolumeLabel(lv_event_t *event)
{
    const int volume = lv_slider_get_value(lv_event_get_target(event));
    lv_label_set_text_fmt(alarmVolumeLabel, "%d/21", volume);
}

void initAlarmPage()
{
    alarmPage = makePage("Alarm settings");
    alarmContent = lv_obj_create(alarmPage);
    lv_obj_set_size(alarmContent, 480, 215);
    lv_obj_set_pos(alarmContent, 0, 55);
    lv_obj_clear_flag(alarmContent, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(alarmContent, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(alarmContent, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(alarmContent, LV_OPA_TRANSP, LV_PART_MAIN);

    makeLabel(alarmContent, "Alarm time", 12, 21);
    alarmFields[0] = makeRoller(alarmContent, 0, 23, 0, 112, -6, 68);
    lv_obj_set_height(alarmFields[0], 72);
    makeLabel(alarmContent, ":", 186, 19);
    alarmFields[1] = makeRoller(alarmContent, 0, 59, 0, 204, -6, 68);
    lv_obj_set_height(alarmFields[1], 72);
    makeLabel(alarmContent, "Enabled", 306, 21);
    alarmEnabledSwitch = lv_switch_create(alarmContent);
    lv_obj_set_pos(alarmEnabledSwitch, 390, 14);

    makeLabel(alarmContent, "Alarm volume", 14, 77);
    alarmVolumeSlider = lv_slider_create(alarmContent);
    lv_obj_set_size(alarmVolumeSlider, 270, 16);
    lv_obj_set_pos(alarmVolumeSlider, 132, 79);
    lv_slider_set_range(alarmVolumeSlider, 0, 21);
    alarmVolumeLabel = makeLabel(alarmContent, "", 414, 77);
    lv_obj_add_event_cb(alarmVolumeSlider, updateAlarmVolumeLabel, LV_EVENT_VALUE_CHANGED, nullptr);

    makeLabel(alarmContent, "Playback", 12, 114);
    const char *modeLabels[] = {"Selected", "Shuffle", "Two tracks"};
    const lv_coord_t modeX[] = {133, 244, 355};
    for (size_t i = 0; i < 3; ++i)
    {
        alarmModeButtons[i] = makeButton(
            alarmContent, modeLabels[i], modeX[i], 103, 104, 34, selectAlarmTrackMode);
        lv_obj_add_flag(alarmModeButtons[i], LV_OBJ_FLAG_CHECKABLE);
        lv_obj_set_style_bg_color(alarmModeButtons[i], lv_color_hex(0x30343A), LV_PART_MAIN);
        lv_obj_set_style_bg_color(alarmModeButtons[i], lv_color_hex(0x2563EB),
                                  LV_PART_MAIN | LV_STATE_CHECKED);
    }

    makeLabel(alarmContent, "Interval", 12, 155);
    alarmIntervalButtons[0] = makeButton(
        alarmContent, "-", 103, 145, 38, 34, adjustAlarmIntervalMinutes);
    alarmIntervalLabel = makeLabel(alarmContent, "0", 151, 155);
    lv_obj_set_width(alarmIntervalLabel, 44);
    lv_obj_set_style_text_align(alarmIntervalLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    alarmIntervalButtons[1] = makeButton(
        alarmContent, "+", 201, 145, 38, 34, adjustAlarmIntervalMinutes);
    makeLabel(alarmContent, "minutes", 248, 155);

    alarmSecondTrackRow = lv_obj_create(alarmContent);
    lv_obj_set_size(alarmSecondTrackRow, 460, 30);
    lv_obj_set_pos(alarmSecondTrackRow, 8, 184);
    lv_obj_clear_flag(alarmSecondTrackRow, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(alarmSecondTrackRow, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(alarmSecondTrackRow, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(alarmSecondTrackRow, LV_OPA_TRANSP, LV_PART_MAIN);
    makeButton(alarmSecondTrackRow, "Choose second", 0, 0, 112, 28,
               openAlarmSecondTrackPicker);
    alarmSecondTrackLabel = makeLabel(alarmSecondTrackRow, "No second track selected", 120, 6);
    lv_obj_set_width(alarmSecondTrackLabel, 330);
    lv_label_set_long_mode(alarmSecondTrackLabel, LV_LABEL_LONG_DOT);

    makeButton(alarmPage, "Choose track", 12, 270, 124, 36, openAlarmTrackPicker);
    alarmTrackLabel = makeLabel(alarmPage, "", 146, 280);
    lv_obj_set_size(alarmTrackLabel, 205, 22);
    lv_label_set_long_mode(alarmTrackLabel, LV_LABEL_LONG_DOT);
    makeButton(alarmPage, "Save alarm", 360, 270, 104, 36, saveAlarm);
    alarmStatusLabel = makeLabel(alarmPage, "", 16, 307);
    refreshAlarmPage();
}

void updateAudioVolumeLabel(lv_event_t *event)
{
    const int volume = lv_slider_get_value(lv_event_get_target(event));
    lv_label_set_text_fmt(audioVolumeLabel, "Volume: %d / 21", volume);
    if (lv_event_get_code(event) == LV_EVENT_RELEASED)
        audioControl.setVolume(static_cast<uint8_t>(volume));
}

bool hasSupportedAudioExtension(const char *path)
{
    const char *extension = std::strrchr(path, '.');
    if (extension == nullptr)
        return false;
    return strcasecmp(extension, ".mp3") == 0 ||
           strcasecmp(extension, ".aac") == 0 ||
           strcasecmp(extension, ".wav") == 0 ||
           strcasecmp(extension, ".m4a") == 0 ||
           strcasecmp(extension, ".flac") == 0;
}

void addFilesFromDirectory(const char *path, uint8_t depth)
{
    if (depth > 8)
        return;

    File directory = SD.open(path);
    if (!directory || !directory.isDirectory())
    {
        if (directory)
            directory.close();
        return;
    }

    while (File entry = directory.openNextFile())
    {
        char childPath[256];
        const char *name = entry.name();
        const bool atRoot = std::strcmp(path, "/") == 0;
        const int written = std::snprintf(childPath, sizeof(childPath), "%s%s%s",
                                          path, atRoot ? "" : "/", name);
        const bool isDirectory = entry.isDirectory();
        entry.close();
        if (written <= 0 || static_cast<size_t>(written) >= sizeof(childPath))
            continue;
        if (isDirectory)
            addFilesFromDirectory(childPath, static_cast<uint8_t>(depth + 1));
        else if ((!filesAudioOnly && !filesSelectingAlarmTrack && !filesSelectingAlarmSecondTrack) ||
                 ((filesSelectingAlarmTrack || filesSelectingAlarmSecondTrack || filesAudioOnly) &&
                  hasSupportedAudioExtension(childPath)))
        {
            lv_obj_t *fileButton = lv_list_add_btn(filesList, nullptr, childPath);
            lv_obj_add_event_cb(fileButton, selectFile, LV_EVENT_CLICKED, nullptr);
        }
    }
    directory.close();
}

void refreshFileList()
{
    if (filesList == nullptr)
        return;
    lv_obj_clean(filesList);
    addFilesFromDirectory("/", 0);
    if (lv_obj_get_child_cnt(filesList) == 0)
        lv_list_add_text(filesList, "No matching files found");
}

void openFilePage(bool selectAlarmTrack, bool selectAlarmSecondTrack, bool audioOnly)
{
    filesSelectingAlarmTrack = selectAlarmTrack;
    filesSelectingAlarmSecondTrack = selectAlarmSecondTrack;
    filesAudioOnly = audioOnly;
    if (filesPage == nullptr)
        initFilesPage();
    refreshFileList();
    _ui_screen_change(&filesPage, LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, nullptr);
}

void selectFile(lv_event_t *event)
{
    lv_obj_t *button = lv_event_get_target(event);
    const char *path = lv_list_get_btn_text(filesList, button);
    if (path == nullptr)
        return;

    if (filesSelectingAlarmTrack || filesSelectingAlarmSecondTrack)
    {
        const bool saved = std::strlen(path) < 128 &&
            (filesSelectingAlarmSecondTrack
                 ? alarmSystem.setAlarmSecondTrackFilePath(path)
                 : alarmSystem.setAlarmTrackFilePath(path));
        if (!saved)
            return;
        filesSelectingAlarmTrack = false;
        filesSelectingAlarmSecondTrack = false;
        refreshAlarmPage();
        _ui_screen_change(&alarmPage, LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, nullptr);
        return;
    }

    if (hasSupportedAudioExtension(path))
        audioControl.connectToSD(path);
}

void refreshNetworkPage()
{
    if (networkPage == nullptr)
        return;
    char ssid[33];
    char password[65];
    networkManager.getCredentials(ssid, sizeof(ssid), password, sizeof(password));
    lv_textarea_set_text(networkSsid, ssid);
    lv_textarea_set_text(networkPassword, password);

    const bool wifiEnabled = networkManager.isWiFiEnabled();
    const bool wifiPersistent = networkManager.isWiFiPersistent();
    if (wifiEnabled)
        lv_obj_add_state(wifiEnabledSwitch, LV_STATE_CHECKED);
    else
        lv_obj_clear_state(wifiEnabledSwitch, LV_STATE_CHECKED);
    if (wifiPersistent)
        lv_obj_add_state(wifiPersistentSwitch, LV_STATE_CHECKED);
    else
        lv_obj_clear_state(wifiPersistentSwitch, LV_STATE_CHECKED);

    Preferences prefs;
    const bool opened = prefs.begin("clockcfg", true);
    const bool timeEnabled = opened ? prefs.getBool("timeSync", true) : true;
    const bool weatherEnabled = opened ? prefs.getBool("weatherSync", true) : true;
    if (opened)
        prefs.end();
    if (timeEnabled)
        lv_obj_add_state(timeSyncSwitch, LV_STATE_CHECKED);
    else
        lv_obj_clear_state(timeSyncSwitch, LV_STATE_CHECKED);
    if (weatherEnabled)
        lv_obj_add_state(weatherSyncSwitch, LV_STATE_CHECKED);
    else
        lv_obj_clear_state(weatherSyncSwitch, LV_STATE_CHECKED);
}

void updateNetworkSwitches(lv_event_t *)
{
    const bool enabled = lv_obj_has_state(wifiEnabledSwitch, LV_STATE_CHECKED);
    bool persistent = lv_obj_has_state(wifiPersistentSwitch, LV_STATE_CHECKED);
    if (!enabled)
    {
        persistent = false;
        lv_obj_clear_state(wifiPersistentSwitch, LV_STATE_CHECKED);
    }
    networkManager.setWiFiEnabled(enabled);
    networkManager.setWiFiPersistent(persistent);
    if (!enabled)
        blynkClient.disconnectViaTaskRunner();
    else if (persistent)
        blynkClient.connect();
}

void updateSyncSwitches(lv_event_t *)
{
    const bool timeEnabled = lv_obj_has_state(timeSyncSwitch, LV_STATE_CHECKED);
    const bool weatherEnabled = lv_obj_has_state(weatherSyncSwitch, LV_STATE_CHECKED);
    Preferences prefs;
    if (!prefs.begin("clockcfg", false))
    {
        lv_label_set_text(networkStatusLabel, "Unable to save sync options.");
        return;
    }
    prefs.putBool("timeSync", timeEnabled);
    prefs.putBool("weatherSync", weatherEnabled);
    prefs.end();
    scheduler.setTimestamps("timeSync", timeEnabled ? std::initializer_list<int16_t>{0}
                                                       : std::initializer_list<int16_t>{});
    scheduler.setTimestamps("weatherSync", weatherEnabled
                                               ? std::initializer_list<int16_t>{2400, 2415, 2430, 2445}
                                               : std::initializer_list<int16_t>{});
}

void syncNow(lv_event_t *)
{
    if (!networkManager.isWiFiEnabled())
    {
        lv_label_set_text(networkStatusLabel, "Enable Wi-Fi before syncing.");
        return;
    }

    timeSync.syncViaTaskRunner();
    weatherSync.syncViaTaskRunner();
    lv_label_set_text(networkStatusLabel, "Time and weather sync requested.");
}

void saveNetwork(lv_event_t *)
{
    const char *ssid = lv_textarea_get_text(networkSsid);
    const char *password = lv_textarea_get_text(networkPassword);
    if (networkManager.setCredentials(ssid, password))
    {
        lv_label_set_text(networkStatusLabel, "Credentials saved.");
        lv_obj_add_flag(networkKeyboard, LV_OBJ_FLAG_HIDDEN);
        lv_keyboard_set_textarea(networkKeyboard, nullptr);
        if (networkManager.isWiFiEnabled())
        {
            lv_label_set_text(networkStatusLabel, "Saved. Connecting with these credentials...");
            blynkClient.connect();
        }
        else
        {
            lv_label_set_text(networkStatusLabel, "Saved. Enable Wi-Fi to connect.");
        }
        openSettings();
    }
    else
    {
        lv_label_set_text(networkStatusLabel, "Could not save credentials.");
        lv_obj_add_flag(networkKeyboard, LV_OBJ_FLAG_HIDDEN);
        lv_keyboard_set_textarea(networkKeyboard, nullptr);
    }
}

void openNetworkScanPage(lv_event_t *)
{
    if (networkScanPage == nullptr)
    {
        networkScanPage = makePage("Choose Wi-Fi network", [](lv_event_t *) {
            _ui_screen_change(&networkPage, LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, nullptr);
        });
        networkScanList = lv_list_create(networkScanPage);
        lv_obj_set_size(networkScanList, 440, 220);
        lv_obj_set_pos(networkScanList, 20, 62);
        networkScanStatusLabel = makeLabel(networkScanPage, "", 20, 286);
        makeButton(networkScanPage, "Rescan", 360, 10, 100, 42, scanForNetworks);
    }

    lv_label_set_text(networkScanStatusLabel, "");
    lv_obj_clean(networkScanList);
    _ui_screen_change(&networkScanPage, LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, nullptr);
    scanForNetworks(nullptr);
}

void scanForNetworks(lv_event_t *)
{
    if (networkScanTimer != nullptr)
    {
        lv_timer_del(networkScanTimer);
        networkScanTimer = nullptr;
    }
    lv_obj_clean(networkScanList);
    networkScanResultCount = 0;

    if (!networkManager.isWiFiEnabled())
    {
        lv_label_set_text(networkScanStatusLabel, "Enable Wi-Fi before scanning.");
        return;
    }
    if (!networkManager.startNetworkScan())
    {
        networkScanWaitingForWiFi = true;
        networkScanStartAttempts = 0;
        lv_label_set_text(networkScanStatusLabel,
                          "Waiting for Wi-Fi connection attempt to stop...");
        networkScanTimer = lv_timer_create(pollNetworkScan, 250, nullptr);
        return;
    }

    networkScanWaitingForWiFi = false;
    lv_label_set_text(networkScanStatusLabel, "Scanning for networks...");
    networkScanTimer = lv_timer_create(pollNetworkScan, 250, nullptr);
}

void pollNetworkScan(lv_timer_t *timer)
{
    (void)timer;
    if (networkScanWaitingForWiFi)
    {
        if (networkManager.startNetworkScan())
        {
            networkScanWaitingForWiFi = false;
            lv_label_set_text(networkScanStatusLabel, "Scanning for networks...");
            return;
        }

        if (++networkScanStartAttempts < 60)
            return;

        networkScanWaitingForWiFi = false;
        lv_timer_del(networkScanTimer);
        networkScanTimer = nullptr;
        lv_label_set_text(networkScanStatusLabel,
                          "Wi-Fi is still in use. Disconnect the active session and retry.");
        return;
    }

    const int count = networkManager.pollNetworkScan(
        networkScanResults, sizeof(networkScanResults) / sizeof(networkScanResults[0]));
    if (count == WIFI_SCAN_IN_PROGRESS)
        return;

    lv_timer_del(networkScanTimer);
    networkScanTimer = nullptr;
    if (count == WIFI_SCAN_ERROR)
    {
        lv_label_set_text(networkScanStatusLabel, "Network scan failed. Tap Rescan to try again.");
        return;
    }
    if (count == 0)
    {
        lv_label_set_text(networkScanStatusLabel,
                          "No visible networks found. Hidden networks can be entered manually.");
        return;
    }

    networkScanResultCount = static_cast<size_t>(count);
    for (size_t i = 0; i < networkScanResultCount; ++i)
    {
        char row[80];
        std::snprintf(row, sizeof(row), "%s  %ld dBm%s",
                      networkScanResults[i].ssid,
                      static_cast<long>(networkScanResults[i].rssi),
                      networkScanResults[i].open ? "  (open)" : "");
        lv_obj_t *button = lv_list_add_btn(networkScanList, nullptr, row);
        lv_obj_add_event_cb(button, selectNetwork, LV_EVENT_CLICKED,
                            reinterpret_cast<void *>(static_cast<uintptr_t>(i)));
    }
    lv_label_set_text(networkScanStatusLabel, "Select a network; hidden networks can be entered manually.");
}

void selectNetwork(lv_event_t *event)
{
    const size_t index = reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
    if (index >= networkScanResultCount)
        return;

    lv_textarea_set_text(networkSsid, networkScanResults[index].ssid);
    lv_textarea_set_text(networkPassword, "");
    lv_label_set_text(networkStatusLabel,
                      networkScanResults[index].open
                          ? "Open network selected. Save credentials to connect."
                          : "Network selected. Enter its password, then save.");
    lv_obj_add_flag(networkKeyboard, LV_OBJ_FLAG_HIDDEN);
    lv_keyboard_set_textarea(networkKeyboard, nullptr);
    _ui_screen_change(&networkPage, LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, nullptr);
}

void focusNetworkInput(lv_event_t *event)
{
    lv_keyboard_set_textarea(networkKeyboard, lv_event_get_target(event));
    lv_obj_clear_flag(networkKeyboard, LV_OBJ_FLAG_HIDDEN);
}

void handleNetworkKeyboard(lv_event_t *event)
{
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_READY || code == LV_EVENT_CANCEL)
    {
        lv_obj_add_flag(networkKeyboard, LV_OBJ_FLAG_HIDDEN);
        lv_keyboard_set_textarea(networkKeyboard, nullptr);
    }
}

void openAlarmTrackPicker(lv_event_t *)
{
    openFilePage(true, false, true);
}

void openAlarmSecondTrackPicker(lv_event_t *)
{
    openFilePage(false, true, true);
}

void openAudioFilePicker(lv_event_t *)
{
    openFilePage(false, false, true);
}

void initTimePage()
{
    timePage = makePage("Set time and date");
    const char *labels[] = {"Year", "Month", "Day", "Hour", "Minute"};
    const int starts[] = {2000, 1, 1, 0, 0};
    const int ends[] = {2099, 12, 31, 23, 59};
    const int x[] = {20, 112, 204, 296, 388};
    for (size_t i = 0; i < 5; ++i)
    {
        makeLabel(timePage, labels[i], x[i], 100);
        timeFields[i] = makeRoller(timePage, starts[i], ends[i], starts[i], x[i], 124,
                                  i == 0 ? 74 : 68);
    }
    timeStatusLabel = makeLabel(timePage, "", 20, 240);
    makeButton(timePage, "Save time", 340, 230, 120, 48, saveTime);
    refreshTimePage();
}

void initAudioPage()
{
    audioPage = makePage("Audio settings");
    audioVolumeLabel = makeLabel(audioPage, "", 30, 90);
    audioVolumeSlider = lv_slider_create(audioPage);
    lv_obj_set_size(audioVolumeSlider, 410, 22);
    lv_obj_set_pos(audioVolumeSlider, 30, 125);
    lv_slider_set_range(audioVolumeSlider, 0, 21);
    lv_slider_set_value(audioVolumeSlider, audioControl.getVolume(), LV_ANIM_OFF);
    lv_label_set_text_fmt(audioVolumeLabel, "Volume: %d / 21", audioControl.getVolume());
    lv_obj_add_event_cb(audioVolumeSlider, updateAudioVolumeLabel, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(audioVolumeSlider, updateAudioVolumeLabel, LV_EVENT_RELEASED, nullptr);
    makeButton(audioPage, "Browse MP3", 30, 185, 140, 48, openAudioFilePicker);
    makeButton(audioPage, "Stop playback", 190, 185, 140, 48, [](lv_event_t *) {
        audioControl.stop();
    });
}

void updateSunriseSetting(lv_event_t *)
{
    const bool enabled = lv_obj_has_state(sunriseEnabledSwitch, LV_STATE_CHECKED);
    if (!alarmSystem.setSunriseEnabled(enabled))
    {
        if (enabled)
            lv_obj_clear_state(sunriseEnabledSwitch, LV_STATE_CHECKED);
        else
            lv_obj_add_state(sunriseEnabledSwitch, LV_STATE_CHECKED);
        lv_label_set_text(ledStatusLabel, "Unable to save sunrise setting.");
        return;
    }
    lv_label_set_text(ledStatusLabel, "");
}

void initLedPage()
{
    ledPage = makePage("Light settings");
    makeLabel(ledPage, "Sunrise alarm (30 minutes)", 20, 92);
    sunriseEnabledSwitch = lv_switch_create(ledPage);
    lv_obj_set_pos(sunriseEnabledSwitch, 330, 84);
    lv_obj_add_event_cb(sunriseEnabledSwitch, updateSunriseSetting,
                        LV_EVENT_VALUE_CHANGED, nullptr);
    ledStatusLabel = makeLabel(ledPage, "", 20, 145);
}

void initNetworkPage()
{
    networkPage = makePage("Network settings");
    networkSsid = lv_textarea_create(networkPage);
    lv_obj_set_size(networkSsid, 145, 34);
    lv_obj_set_pos(networkSsid, 18, 58);
    lv_textarea_set_one_line(networkSsid, true);
    lv_textarea_set_max_length(networkSsid, 32);
    lv_textarea_set_placeholder_text(networkSsid, "Wi-Fi SSID");
    lv_obj_add_event_cb(networkSsid, focusNetworkInput, LV_EVENT_FOCUSED, nullptr);
    makeButton(networkPage, "Scan", 169, 58, 68, 34, openNetworkScanPage);

    networkPassword = lv_textarea_create(networkPage);
    lv_obj_set_size(networkPassword, 221, 34);
    lv_obj_set_pos(networkPassword, 247, 58);
    lv_textarea_set_one_line(networkPassword, true);
    lv_textarea_set_password_mode(networkPassword, false);
    lv_textarea_set_max_length(networkPassword, 64);
    lv_textarea_set_placeholder_text(networkPassword, "Wi-Fi password");
    lv_obj_add_event_cb(networkPassword, focusNetworkInput, LV_EVENT_FOCUSED, nullptr);

    makeLabel(networkPage, "Wi-Fi enabled", 18, 104);
    wifiEnabledSwitch = lv_switch_create(networkPage);
    lv_obj_set_pos(wifiEnabledSwitch, 140, 99);

    makeLabel(networkPage, "Stay connected", 247, 104);
    wifiPersistentSwitch = lv_switch_create(networkPage);
    lv_obj_set_pos(wifiPersistentSwitch, 405, 99);

    makeLabel(networkPage, "Sync time", 18, 151);
    timeSyncSwitch = lv_switch_create(networkPage);
    lv_obj_set_pos(timeSyncSwitch, 140, 146);

    makeLabel(networkPage, "Sync weather", 247, 151);
    weatherSyncSwitch = lv_switch_create(networkPage);
    lv_obj_set_pos(weatherSyncSwitch, 405, 146);

    lv_obj_add_event_cb(wifiEnabledSwitch, updateNetworkSwitches, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(wifiPersistentSwitch, updateNetworkSwitches, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(timeSyncSwitch, updateSyncSwitches, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(weatherSyncSwitch, updateSyncSwitches, LV_EVENT_VALUE_CHANGED, nullptr);
    networkStatusLabel = makeLabel(networkPage, "", 18, 246);
    makeButton(networkPage, "Sync now", 18, 196, 180, 42, syncNow);
    makeButton(networkPage, "Save credentials", 278, 196, 180, 42, saveNetwork);

    networkKeyboard = lv_keyboard_create(networkPage);
    lv_obj_set_size(networkKeyboard, 480, 120);
    lv_obj_align(networkKeyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(networkKeyboard, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(networkKeyboard, handleNetworkKeyboard, LV_EVENT_ALL, nullptr);
    lv_obj_add_event_cb(networkSsid, handleNetworkKeyboard, LV_EVENT_READY, nullptr);
    lv_obj_add_event_cb(networkPassword, handleNetworkKeyboard, LV_EVENT_READY, nullptr);
    refreshNetworkPage();
}

void initFilesPage()
{
    filesPage = makePage("SD card files");
    filesList = lv_list_create(filesPage);
    lv_obj_set_size(filesList, 440, 245);
    lv_obj_set_pos(filesList, 20, 62);
}
} // namespace

extern "C" void ui_open_time_settings(void)
{
    if (timePage == nullptr)
        initTimePage();
    refreshTimePage();
    _ui_screen_change(&timePage, LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, nullptr);
}

extern "C" void ui_open_alarm_settings(void)
{
    if (alarmPage == nullptr)
        initAlarmPage();
    refreshAlarmPage();
    _ui_screen_change(&alarmPage, LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, nullptr);
}

extern "C" void ui_open_audio_settings(void)
{
    if (audioPage == nullptr)
        initAudioPage();
    const uint8_t volume = audioControl.getVolume();
    lv_slider_set_value(audioVolumeSlider, volume, LV_ANIM_OFF);
    lv_label_set_text_fmt(audioVolumeLabel, "Volume: %u / 21", static_cast<unsigned>(volume));
    _ui_screen_change(&audioPage, LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, nullptr);
}

extern "C" void ui_open_network_settings(void)
{
    if (networkPage == nullptr)
        initNetworkPage();
    refreshNetworkPage();
    _ui_screen_change(&networkPage, LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, nullptr);
}

extern "C" void ui_open_led_settings(void)
{
    if (ledPage == nullptr)
        initLedPage();
    if (alarmSystem.getSunriseEnabled())
        lv_obj_add_state(sunriseEnabledSwitch, LV_STATE_CHECKED);
    else
        lv_obj_clear_state(sunriseEnabledSwitch, LV_STATE_CHECKED);
    lv_label_set_text(ledStatusLabel, "");
    _ui_screen_change(&ledPage, LV_SCR_LOAD_ANIM_FADE_ON, 150, 0, nullptr);
}

extern "C" void ui_open_files(void)
{
    openFilePage(false, false, false);
}
