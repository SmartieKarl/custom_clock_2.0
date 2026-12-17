#pragma once
#include <Arduino.h>
#include <freertos/semphr.h>

struct WiFiNetworkInfo
{
    char ssid[33];
    int32_t rssi;
    bool open;
};

constexpr int WIFI_SCAN_IN_PROGRESS = -1;
constexpr int WIFI_SCAN_ERROR = -2;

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
    bool startNetworkScan();
    int pollNetworkScan(WiFiNetworkInfo *results, size_t capacity);

  private:
    uint8_t users_;
    bool persistent_;
    bool enabled_;
    bool connecting_;
    bool scanning_;
    bool scanRequested_;
    char ssid_[33];
    char password_[65];

    mutable SemaphoreHandle_t mutex_; // Mutex safety
};

extern NetworkManager networkManager; // Universal NetworkManager