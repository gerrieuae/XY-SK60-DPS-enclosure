/**
 * @file webServer.h
 * @brief Mounts LittleFS and serves the web UI (control/data/) over HTTP.
 *
 * Phase 2 scope only: static file serving. The /ws WebSocket endpoint for live telemetry and
 * control commands is added in Phase 3/4 (see control/CLAUDE.md §7/§10).
 */
#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Mounts LittleFS and starts the async HTTP server serving control/data/ at "/".
 *
 * Call once from setup(), after wifiApInit(). This is a one-time, setup-only call; the
 * resulting AsyncWebServer runs its own non-blocking event-driven I/O and needs no process()
 * call from loop().
 *
 * @return true if LittleFS mounted successfully. The HTTP server is still started either way
 *         (it will just have no files to serve if LittleFS failed), so a client can still see a
 *         clear error rather than nothing responding at all.
 */
bool webServerInit(void);

#ifdef __cplusplus
}
#endif

#endif /* WEB_SERVER_H */
