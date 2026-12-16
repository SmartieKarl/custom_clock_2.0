#include "network_manager.h"
#include "config.h"
#include "log.h"
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <cstring>

NetworkManager networkManager; // Global shared instance

NetworkManager::NetworkManager()
    : users_(0), persistent_(false), enabled_(true), connecting_(false),
      ssid_{}, password_{}, mutex_(NULL)
{
}

void NetworkManager::begin()
{
    mutex_ = xSemaphoreCreateMutex();
    if (mutex_ == NULL)
    {
        LOG.log("STARTUP FAILURE: Network manager could not create its synchronization mutex.");
        return;
    }

    Preferences prefs;
    if (!prefs.begin("network", false))
    {
        Serial.println("NetworkManager: unable to open preferences.");
        LOG.log("STARTUP WARNING: Network preferences could not be opened; using built-in Wi-Fi credentials.");
        std::strncpy(ssid_, WIFI_SSID, sizeof(ssid_) - 1);
        std::strncpy(password_, WIFI_PASSWORD, sizeof(password_) - 1);
        return;
    }

    const String ssid = prefs.getString("ssid", WIFI_SSID);
    const String password = prefs.getString("password", WIFI_PASSWORD);
    std::strncpy(ssid_, ssid.c_str(), sizeof(ssid_) - 1);
    std::strncpy(password_, password.c_str(), sizeof(password_) - 1);
    enabled_ = prefs.getBool("enabled", true);
    persistent_ = prefs.getBool("persistent", false);
    prefs.end();
}

bool NetworkManager::startWiFiSession()
{
    // 30 sec timeout to prevent deadlock
    // This is the queue if another user is using the wifi
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(10000)) != pdTRUE)
        return false;
    if (!enabled_)
    {
        xSemaphoreGive(mutex_);
        return false;
    }

    unsigned long waitStart = millis();
    while (connecting_)
    {
        if (millis() - waitStart > 30000) // Timeout after 30s
        {
            xSemaphoreGive(mutex_);
            return false;
        }

        // Release mutex while waiting
        xSemaphoreGive(mutex_);
        vTaskDelay(pdMS_TO_TICKS(50));

        // Re-acquire
        if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(10000)) != pdTRUE)
            return false;
    }
    if (!enabled_)
    {
        xSemaphoreGive(mutex_);
        return false;
    }

    if (users_ == 0 && WiFi.status() != WL_CONNECTED)
    {
        connecting_ = true;
        char ssid[sizeof(ssid_)];
        char password[sizeof(password_)];
        std::snprintf(ssid, sizeof(ssid), "%s", ssid_);
        std::snprintf(password, sizeof(password), "%s", password_);
        WiFi.mode(WIFI_STA);
        WiFi.begin(ssid, password);

        unsigned long start = millis();

        xSemaphoreGive(mutex_);
        while (WiFi.status() != WL_CONNECTED && (millis() - start < 15000))
        {
            vTaskDelay(pdMS_TO_TICKS(100));
        }

        // Re-acquire mutex and update connecting_
        if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(10000)) != pdTRUE)
            return false;
        connecting_ = false;

        if (!enabled_ || WiFi.status() != WL_CONNECTED)
        {
            if (users_ == 0)
            {
                WiFi.disconnect();
                WiFi.mode(WIFI_OFF);
            }
            xSemaphoreGive(mutex_);
            return false;
        }
    }

    users_++;
    xSemaphoreGive(mutex_);
    return true;
}

void NetworkManager::endWiFiSession()
{
    xSemaphoreTake(mutex_, pdMS_TO_TICKS(10000));
    if (users_ > 0)
        users_--;

    // Disconnect if no users and not in persistent mode
    if (users_ == 0 && !persistent_)
    {
        WiFi.disconnect();
        WiFi.mode(WIFI_OFF);
    }

    xSemaphoreGive(mutex_);
}

void NetworkManager::setWiFiPersistent(bool persistent)
{
    xSemaphoreTake(mutex_, pdMS_TO_TICKS(10000));
    persistent_ = persistent;
    Preferences prefs;
    if (prefs.begin("network", false))
    {
        prefs.putBool("persistent", persistent);
        prefs.end();
    }
    else
    {
        Serial.println("NetworkManager: unable to save Wi-Fi persistence setting.");
    }
    Serial.print("WiFi persistent mode: ");
    Serial.println(persistent ? "ENABLED" : "DISABLED");
    xSemaphoreGive(mutex_);
}

bool NetworkManager::isWiFiPersistent() const
{
    xSemaphoreTake(mutex_, pdMS_TO_TICKS(10000));
    bool result = persistent_;
    xSemaphoreGive(mutex_);
    return result;
}

void NetworkManager::setWiFiEnabled(bool enabled)
{
    xSemaphoreTake(mutex_, pdMS_TO_TICKS(10000));
    enabled_ = enabled;
    if (!enabled)
        persistent_ = false;
    Preferences prefs;
    if (prefs.begin("network", false))
    {
        prefs.putBool("enabled", enabled);
        if (!enabled)
            prefs.putBool("persistent", false);
        prefs.end();
    }
    else
    {
        Serial.println("NetworkManager: unable to save Wi-Fi enabled setting.");
    }
    if (!enabled && users_ == 0)
    {
        WiFi.disconnect();
        WiFi.mode(WIFI_OFF);
    }
    xSemaphoreGive(mutex_);
}

bool NetworkManager::isWiFiEnabled() const
{
    xSemaphoreTake(mutex_, pdMS_TO_TICKS(10000));
    const bool result = enabled_;
    xSemaphoreGive(mutex_);
    return result;
}

bool NetworkManager::setCredentials(const char *ssid, const char *password)
{
    if (ssid == nullptr || password == nullptr ||
        std::strlen(ssid) == 0 || std::strlen(ssid) >= sizeof(ssid_) ||
        std::strlen(password) >= sizeof(password_))
        return false;

    Preferences prefs;
    if (!prefs.begin("network", false))
        return false;

    const size_t ssidBytes = prefs.putString("ssid", ssid);
    const size_t passwordBytes = prefs.putString("password", password);
    prefs.end();
    if (ssidBytes == 0 || (password[0] != '\0' && passwordBytes == 0))
        return false;

    xSemaphoreTake(mutex_, pdMS_TO_TICKS(10000));
    std::strncpy(ssid_, ssid, sizeof(ssid_) - 1);
    std::strncpy(password_, password, sizeof(password_) - 1);
    xSemaphoreGive(mutex_);
    return true;
}

void NetworkManager::getCredentials(char *ssid, size_t ssidSize, char *password, size_t passwordSize) const
{
    if (ssid == nullptr || ssidSize == 0 || password == nullptr || passwordSize == 0)
        return;

    xSemaphoreTake(mutex_, portMAX_DELAY);
    std::snprintf(ssid, ssidSize, "%s", ssid_);
    std::snprintf(password, passwordSize, "%s", password_);
    xSemaphoreGive(mutex_);
}