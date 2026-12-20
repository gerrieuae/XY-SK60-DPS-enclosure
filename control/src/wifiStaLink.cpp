/**
 * @file wifiStaLink.cpp
 * @brief Implementation of the WiFi station connection and mDNS bring-up (see wifiStaLink.h).
 */
#include "wifiStaLink.h"

#include <ESPmDNS.h>
#include <WiFi.h>

#include "gprintf.h"
#include "hardware.h"

/**
 * @brief Radio transmit power. At the default 20 dBm the ESP32-C3 Super Mini on the bench
 * (2026-12-20) could not join or hold the network; at 8.5 dBm it joined at once.
 */
#define WIFI_STA_TX_POWER (WIFI_POWER_8_5dBm)

/**
 * @brief WiFi station connection states driven by wifiStaProcess().
 */
typedef enum
{
    WIFI_STA_STATE_CONNECTING, /**< Waiting for WiFi.begin()/reconnect() to complete. */
    WIFI_STA_STATE_CONNECTED   /**< Link is up; mDNS has been started. */
} wifi_sta_state_t;

static wifi_sta_state_t gWifiStaState = WIFI_STA_STATE_CONNECTING;
static uint32_t gLastReconnectAttemptTimestamp = 0U;

/**
 * @brief Logs the current station IP and starts the mDNS responder. Called once, the moment
 * the connection first comes up.
 */
static void announceConnected(void)
{
    IPAddress staIpAddress = WiFi.localIP();

    gDBG("WiFi STA joined \"%s\", IP %u.%u.%u.%u\n", WIFI_STA_SSID,
         (unsigned)staIpAddress[0], (unsigned)staIpAddress[1],
         (unsigned)staIpAddress[2], (unsigned)staIpAddress[3]);

    if (MDNS.begin(WIFI_MDNS_HOSTNAME))
    {
        MDNS.addService("http", "tcp", (uint16_t)HTTP_SERVER_PORT);
        gDBG("mDNS responder up - control page reachable at http://%s.local\n",
             WIFI_MDNS_HOSTNAME);
    }
    else
    {
        gDBG("mDNS responder FAILED to start\n");
    }
}

bool wifiStaInit(void)
{
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_STA_SSID, WIFI_STA_PASSWORD);
    /* Only takes effect once the radio has been started, so it must follow begin(). */
    if (!WiFi.setTxPower(WIFI_STA_TX_POWER))
    {
        gDBG("WiFi TX power could not be set\n");
    }

    gWifiStaState = WIFI_STA_STATE_CONNECTING;
    gLastReconnectAttemptTimestamp = millis();

    gDBG("WiFi STA connecting to \"%s\"...\n", WIFI_STA_SSID);

    return true;
}

void wifiStaProcess(void)
{
    switch (gWifiStaState)
    {
        case WIFI_STA_STATE_CONNECTING:
            if (WiFi.status() == WL_CONNECTED)
            {
                gWifiStaState = WIFI_STA_STATE_CONNECTED;
                announceConnected();
            }
            else if ((millis() - gLastReconnectAttemptTimestamp) >= WIFI_STA_RECONNECT_INTERVAL_MS)
            {
                gLastReconnectAttemptTimestamp = millis();
                gDBG("WiFi STA still connecting to \"%s\"...\n", WIFI_STA_SSID);
            }
            break;

        case WIFI_STA_STATE_CONNECTED:
            if (WiFi.status() != WL_CONNECTED)
            {
                gDBG("WiFi STA link to \"%s\" lost - reconnecting\n", WIFI_STA_SSID);
                gWifiStaState = WIFI_STA_STATE_CONNECTING;
                gLastReconnectAttemptTimestamp = millis();
                WiFi.reconnect();
            }
            break;

        default:
            gWifiStaState = WIFI_STA_STATE_CONNECTING;
            break;
    }
}
