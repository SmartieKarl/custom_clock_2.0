// #define BLYNK_DEBUG
// #define BLYNK_PRINT Serial
#include "blynk_client.h"
#include "command_interface.h"
#include "led_config.h"
#include "log.h"
#include "network_manager.h"
#include "scheduler.h"
#include "ui_events.h"

#include <BlynkSimpleEsp32.h>
#include <FastLED.h>
#include <cstring>

namespace
{
constexpr uint32_t CONNECT_REQUEST = 1u << 0;
constexpr uint32_t TOGGLE_REQUEST = 1u << 1;
constexpr uint32_t DISCONNECT_REQUEST = 1u << 2;
}

BlynkClient blynkClient; // Global shared instance

extern CRGB leds[NUM_LEDS];

BlynkClient::BlynkClient()
    : taskHandle_(NULL), startupConnectionAttempted_(false)
{
}

bool BlynkClient::begin()
{
    Serial.println("BlynkClient: begin() called.");
    if (!scheduler.registerCallback(
            "blynkClient",
            [](void *context)
            {
                static_cast<BlynkClient *>(context)->connect();
            },
            this))
    {
        Serial.println("BlynkClient: Failed to start!");
        return false;
    }

    Blynk.config(BLYNK_AUTH);

    xTaskCreatePinnedToCore(
        taskRunner_,
        "BlynkClientTask",
        8192,
        this,
        1,
        &taskHandle_,
        0);

    return taskHandle_ != NULL;
}

bool BlynkClient::connectUtil()
{
    constexpr int MAX_RETRIES = 5;
    constexpr unsigned long BURST_MS = 20000; // How long the ocnnect session will stay open

    const bool reportStartupFailure =
        !startupConnectionAttempted_ && networkManager.isWiFiEnabled();
    startupConnectionAttempted_ = true;
    const bool persistent = networkManager.isWiFiPersistent();
    bool connected = false;
    const int retries = persistent ? 1 : MAX_RETRIES;

    for (int i = 0; i < retries && !connected; ++i)
    {
        if (!networkManager.isWiFiEnabled())
            break;
        Serial.println("BlynkClient: attempting to connect to WiFi");
        if (networkManager.startWiFiSession())
        {
            Serial.println("BlynkClient: WiFi connected successfully.");
            connected = true;
        }
        else if (!persistent)
        {
            Serial.printf("BlynkClient: WiFi failed. Retrying... (%d/%d)\n", i + 1, MAX_RETRIES);
        }
    }

    if (!connected)
    {
        Serial.println("BlynkClient: failed to connect to Blynk cloud.");
        if (reportStartupFailure)
            LOG.log("STARTUP FAILURE: Initial Blynk connection failed because Wi-Fi could not be established.");
        setBlynkConnectionState(false);
        return false;
    }

    Blynk.connect(10000);

    if (!Blynk.connected())
    {
        if (reportStartupFailure)
            LOG.log("STARTUP FAILURE: Wi-Fi connected, but the initial Blynk cloud connection failed.");
        setBlynkConnectionState(false);
        networkManager.endWiFiSession();
        return false;
    }

    const unsigned long start = millis();
    while (networkManager.isWiFiPersistent() || millis() - start < BURST_MS)
    {
        Blynk.run();
        flushLogs_();

        uint32_t notification = 0;
        if (xTaskNotifyWait(0, UINT32_MAX, &notification, 0) == pdTRUE &&
            (notification & (TOGGLE_REQUEST | DISCONNECT_REQUEST)) != 0)
        {
            Blynk.disconnect();
            break;
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }

    Blynk.disconnect();
    setBlynkConnectionState(false);
    networkManager.endWiFiSession();
    Serial.println("BlynkClient: WiFi session ended.");
    return true;
}

// Notifies the taskRunner to run sync(). Recommended to prevent blocking.
void BlynkClient::connect()
{
    if (taskHandle_ == NULL)
    {
        Serial.println("BlynkClient: cannot request connection; task is not running.");
        return;
    }

    if (xTaskNotify(taskHandle_, CONNECT_REQUEST, eSetBits) != pdPASS)
        Serial.println("BlynkClient: failed to queue connection request.");
}

bool BlynkClient::toggleConnectionViaTaskRunner()
{
    if (taskHandle_ == NULL)
    {
        Serial.println("BlynkClient: cannot toggle connection; task is not running.");
        return false;
    }

    if (xTaskNotify(taskHandle_, TOGGLE_REQUEST, eSetBits) != pdPASS)
    {
        Serial.println("BlynkClient: failed to queue connection toggle.");
        return false;
    }

    return true;
}

void BlynkClient::disconnectViaTaskRunner()
{
    if (taskHandle_ == NULL)
    {
        Serial.println("BlynkClient: cannot disconnect; task is not running.");
        return;
    }

    if (xTaskNotify(taskHandle_, DISCONNECT_REQUEST, eSetBits) != pdPASS)
        Serial.println("BlynkClient: failed to queue disconnect request.");
}

void BlynkClient::taskRunner_(void *pvParameters)
{
    BlynkClient *instance = static_cast<BlynkClient *>(pvParameters);

    for (;;)
    {
        uint32_t notification = 0;
        if (xTaskNotifyWait(0, UINT32_MAX, &notification, portMAX_DELAY) != pdTRUE)
            continue;

        if ((notification & TOGGLE_REQUEST) != 0)
        {
            if (Blynk.connected())
            {
                Blynk.disconnect();
                networkManager.endWiFiSession();
                setBlynkConnectionState(false);
            }
            else
            {
                instance->connectUtil();
            }
        }
        else if ((notification & DISCONNECT_REQUEST) != 0)
        {
            if (Blynk.connected())
            {
                Blynk.disconnect();
                networkManager.endWiFiSession();
            }
            setBlynkConnectionState(false);
        }
        else if ((notification & CONNECT_REQUEST) != 0)
        {
            instance->connectUtil();
        }
    }
}

// Blynk macro compatability layers

// cmd stream
void BlynkClient::handleVirtualWrite_0_(const char *param)
{
    Serial.println("BlynkClient: virtual write received");
    if (param == nullptr || std::strncmp(param, "[CLK]:", 6) == 0)
        return;

    char response[CommandInterface::OUTPUT_BUFFER_SIZE];
    if (!commandInterface.executeCommandLine(param, response, sizeof(response)))
    {
        Serial.println("BlynkClient: command execution failed.");
        return;
    }

    if (response[0] != '\0')
    {
        // Write and notify
        Blynk.virtualWrite(V0, response);
        Blynk.logEvent("clock_reply", response);
        Serial.printf("rsp <%s> written to pin V0.", response);
    }
}

// On connect
void BlynkClient::handleConnected_()
{
    Serial.println("BlynkClient: connected");
    setBlynkConnectionState(true);
    Blynk.sendCmd(BLYNK_CMD_PING);
    Blynk.syncAll();

    flushLogs_();
}

void BlynkClient::flushLogs_()
{
    char buf[LOG_ENTRY_SIZE];
    String summary;

    while (LOG.pop(buf))
    {
        summary += buf;
        summary += "\n";
    }

    if (summary.length())
    {
        Blynk.virtualWrite(V1, summary);
        Blynk.logEvent("clock_log", summary);
    }
}

void BlynkClient::handleDisconnected_()
{
    Serial.println("BlynkClient: disconnected");
    setBlynkConnectionState(false);
}

// Command stream macro
BLYNK_WRITE(V0)
{
    blynkClient.handleVirtualWrite_0_(param.asStr());
}

// V1 is the Log output stream. Not read

// LED color stream macro (param string, 3 seperate color values)
BLYNK_WRITE(V2)
{
    int r = param[0].asInt();
    int g = param[1].asInt();
    int b = param[2].asInt();

    ledConfig.color = CRGB(r, g, b);

    fill_solid(leds, NUM_LEDS, ledConfig.color);
    FastLED.show();
}

// LED toggle stream macro (param 0-1)
BLYNK_WRITE(V3)
{
    bool ledsOn = param.asInt(); // data stream should only accept 1 or 0

    if (ledsOn)
    {
        ledConfig.override = true;
        fill_solid(leds, NUM_LEDS, ledConfig.color);
        FastLED.setBrightness(ledConfig.brightness);
        FastLED.show();
    }
    else
    {
        ledConfig.override = false;
        fill_solid(leds, NUM_LEDS, CRGB::Black);
        FastLED.show();
    }
}

// LED brightness stream macro (param 0-100)
BLYNK_WRITE(V4)
{
    ledConfig.brightness = map(param.asInt(), 0, 100, 0, 255);

    if (ledConfig.override)
    {
        FastLED.setBrightness(ledConfig.brightness);
        FastLED.show();
        Serial.printf("Set led brightness to %d.\n", ledConfig.brightness);
    }
}

// LED animation speed stream macro (param 0-10000)
BLYNK_WRITE(V5)
{
    ledConfig.animationSpeedMs = param.asInt();

    // Future logic for animations here
}

// Blynk on connect macro
BLYNK_CONNECTED()
{
    blynkClient.handleConnected_();
}

BLYNK_DISCONNECTED()
{
    blynkClient.handleDisconnected_();
}