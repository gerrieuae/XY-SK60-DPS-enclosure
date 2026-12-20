/**
 * @file wifiStaLink.h
 * @brief Joins the home WiFi network as a station (STA-only mode, see CLAUDE.md §0) and
 * publishes an mDNS hostname so the control page stays reachable at a fixed name even if the
 * router hands out a different DHCP address.
 */
#ifndef WIFI_STA_H
#define WIFI_STA_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Starts the WiFi station connection attempt. Call once from setup(), before
 * webServerInit(). Non-blocking: returns immediately once the connection attempt has been
 * issued; call wifiStaProcess() from loop() to monitor and maintain the connection afterward.
 *
 * @return true if the STA mode/connect call was issued, false on a WiFi hardware error.
 */
bool wifiStaInit(void);

/**
 * @brief Monitors the WiFi station connection and keeps it alive: logs the IP and starts the
 * mDNS responder the moment the connection first comes up, and retries the connection on an
 * interval if it drops. Must be called from loop() on every pass; never blocks.
 */
void wifiStaProcess(void);

#ifdef __cplusplus
}
#endif

#endif /* WIFI_STA_H */
