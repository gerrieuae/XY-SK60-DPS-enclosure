/**
 * @file wsTelemetry.h
 * @brief Broadcasts the PSU telemetry snapshot to every connected WebSocket client on /ws,
 * using the JSON schema in control/CLAUDE.md §7.
 *
 * Phase 3 scope only: broadcast direction. Receiving setVSet/setISet/setOutput commands from
 * clients is Phase 4 (see control/CLAUDE.md §10).
 */
#ifndef WS_TELEMETRY_H
#define WS_TELEMETRY_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Registers the /ws WebSocket endpoint on the HTTP server from webServer.h.
 *
 * Call once from setup(), after webServerInit().
 *
 * @return true if the endpoint was registered; false if webServerInit() has not run yet.
 */
bool wsTelemetryInit(void);

/**
 * @brief Broadcasts a fresh telemetry snapshot to all connected clients on PSU_POLL_INTERVAL_MS
 * cadence (same cadence as the PSU poll cycle itself, per CLAUDE.md §7). No-op, and cheap, when
 * no client is connected. Must be called from loop() on every pass; never blocks.
 */
void wsTelemetryProcess(void);

#ifdef __cplusplus
}
#endif

#endif /* WS_TELEMETRY_H */
