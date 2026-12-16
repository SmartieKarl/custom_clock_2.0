#pragma once
#include <Arduino.h>
#include <freertos/semphr.h>

// network_manager.h
// Thread-safe, client-based network connection manager module

class NetworkManager
{
  public:
    NetworkManager();

    void begin();

    bool startWiFiSession();
    void endWiFiSession();

    // WiFi persistence control (persistent keeps WiFi connected)
    void setWiFiPersistent(bool persistent);
    bool isWiFiPersistent() const;
    void setWiFiEnabled(bool enabled);
    bool isWiFiEnabled() const;
    bool setCredentials(const char *ssid, const char *password);
    void getCredentials(char *ssid, size_t ssidSize, char *password, size_t passwordSize) const;

  private:
    uint8_t users_;
    bool persistent_;
    bool enabled_;
    bool connecting_;
    char ssid_[33];
    char password_[65];

    mutable SemaphoreHandle_t mutex_; // Mutex safety
};

extern NetworkManager networkManager; // Universal NetworkManager