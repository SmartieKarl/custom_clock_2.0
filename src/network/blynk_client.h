#pragma once

#include <Arduino.h>
#include "config.h"

// blynk_client.h
// Hosts a FreeRTOS task that manages the Blynk connection and callbacks.

class BlynkClient
{
  public:
    BlynkClient();

    bool begin();
    void connect();
    bool toggleConnectionViaTaskRunner();
    void disconnectViaTaskRunner();

  private:
    bool connectUtil(); // Use connect to protect against races
    void flushLogs_();
    TaskHandle_t taskHandle_;
    bool startupConnectionAttempted_;

  public:
    void handleVirtualWrite_0_(const char *param);

    void handleConnected_();
    void handleDisconnected_();

  private:
    static void taskRunner_(void *pvParameters);
};

extern BlynkClient blynkClient; // Universal Blynk client