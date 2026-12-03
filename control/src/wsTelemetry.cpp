/**
 * @file wsTelemetry.cpp
 * @brief Implementation of the /ws telemetry broadcast (see wsTelemetry.h).
 */
#include "wsTelemetry.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <string.h>

#include "gprintf.h"
#include "hardware.h"
#include "psuModbus.h"
#include "webServer.h"

/** @brief Worst-case size of one serialized telemetry snapshot (see CLAUDE.md §7 schema). */
#define WS_TELEMETRY_SNAPSHOT_BUFFER_LEN (256U)

static AsyncWebSocket gTelemetryWebSocket("/ws");
static uint32_t gLastBroadcastTimestamp = 0U;

/**
 * @brief Builds the current telemetry JSON snapshot into buffer, per CLAUDE.md §7's schema.
 *
 * @param[out] buffer     Destination buffer.
 * @param[in]  bufferSize Capacity of buffer in bytes.
 * @return Number of bytes written, excluding the null terminator; 0 on failure.
 */
static size_t buildTelemetrySnapshot(char *buffer, size_t bufferSize)
{
    psu_telemetry_t telemetry;
    JsonDocument doc;

    psuModbusGetTelemetry(&telemetry);

    doc["vout"] = telemetry.vOutVolts;
    doc["iout"] = telemetry.iOutAmps;
    doc["power"] = telemetry.powerWatts;
    doc["uin"] = telemetry.uInVolts;
    doc["tin"] = telemetry.tInCelsius;
    if (telemetry.tExValid)
    {
        doc["tex"] = telemetry.tExCelsius;
    }
    else
    {
        doc["tex"] = nullptr;
    }
    doc["cvcc"] = (telemetry.cvccMode == PSU_CVCC_MODE_CC) ? "CC" : "CV";
    doc["protect"] = (uint8_t)telemetry.protectCode;
    doc["onoff"] = telemetry.outputOn;
    doc["locked"] = telemetry.locked;
    doc["vset"] = telemetry.vSetVolts;
    doc["iset"] = telemetry.iSetAmps;
    doc["linkOk"] = telemetry.linkOk;

    return serializeJson(doc, buffer, bufferSize);
}

/**
 * @brief Parses one command frame ({"cmd":"setVSet"|"setISet"|"setOutput"|"setLock","value":...},
 * see CLAUDE.md §7) and dispatches it into the Modbus write queue. Unknown/malformed frames are
 * silently ignored - clients are untrusted input, never a reason to crash or log spam.
 *
 * @param[in] data Raw command frame bytes (not null-terminated).
 * @param[in] len  Length of data in bytes.
 */
static void handleCommandFrame(const uint8_t *data, size_t len)
{
    JsonDocument doc;

    if (deserializeJson(doc, (const char *)data, len) != DeserializationError::Ok)
    {
        return;
    }

    const char *cmd = doc["cmd"] | "";

    if (strcmp(cmd, "setVSet") == 0)
    {
        (void)psuModbusSetVoltage(doc["value"] | 0.0f);
    }
    else if (strcmp(cmd, "setISet") == 0)
    {
        (void)psuModbusSetCurrent(doc["value"] | 0.0f);
    }
    else if (strcmp(cmd, "setOutput") == 0)
    {
        (void)psuModbusSetOutput(doc["value"] | false);
    }
    else if (strcmp(cmd, "setLock") == 0)
    {
        (void)psuModbusSetLock(doc["value"] | false);
    }
}

/**
 * @brief AsyncWebSocket event callback for the /ws endpoint: sends a fresh snapshot to any
 * newly-connected client immediately (so it is never blank), parses control commands from
 * WS_EVT_DATA, and logs connect/disconnect/error for visibility with multiple simultaneous
 * clients.
 *
 * @param[in] server Owning WebSocket (unused).
 * @param[in] client The client the event concerns.
 * @param[in] type   Event kind.
 * @param[in] arg    Event-specific argument: an AwsFrameInfo* for WS_EVT_DATA.
 * @param[in] data   Event-specific payload: the frame bytes for WS_EVT_DATA.
 * @param[in] len    Length of data.
 */
static void onTelemetryWsEvent(AsyncWebSocket *server, AsyncWebSocketClient *client,
                                AwsEventType type, void *arg, uint8_t *data, size_t len)
{
    (void)server;

    switch (type)
    {
        case WS_EVT_CONNECT:
        {
            char snapshot[WS_TELEMETRY_SNAPSHOT_BUFFER_LEN];
            size_t snapshotLength = buildTelemetrySnapshot(snapshot, sizeof(snapshot));

            gDBG("WebSocket client #%u connected (%u total)\n", (unsigned)client->id(),
                 (unsigned)gTelemetryWebSocket.count());
            if (snapshotLength > 0U)
            {
                client->text(snapshot, snapshotLength);
            }
            break;
        }

        case WS_EVT_DISCONNECT:
            gDBG("WebSocket client disconnected (%u remaining)\n",
                 (unsigned)gTelemetryWebSocket.count());
            break;

        case WS_EVT_DATA:
        {
            AwsFrameInfo *frameInfo = (AwsFrameInfo *)arg;

            /* Only handle a complete, unfragmented text frame - a command is always small
             * enough to arrive in one frame, so a fragmented one is malformed input. */
            if ((frameInfo != NULL) && frameInfo->final && (frameInfo->index == 0U) &&
                (frameInfo->len == len) && (frameInfo->opcode == WS_TEXT))
            {
                handleCommandFrame(data, len);
            }
            break;
        }

        case WS_EVT_ERROR:
            gDBG("WebSocket client #%u error\n", (unsigned)client->id());
            break;

        case WS_EVT_PONG:
        default:
            break;
    }
}

bool wsTelemetryInit(void)
{
    AsyncWebServer *httpServer = webServerGetInstance();

    if (httpServer == NULL)
    {
        return false;
    }

    gTelemetryWebSocket.onEvent(onTelemetryWsEvent);
    httpServer->addHandler(&gTelemetryWebSocket);

    gLastBroadcastTimestamp = millis();

    gDBG("WebSocket telemetry endpoint registered at /ws\n");
    return true;
}

void wsTelemetryProcess(void)
{
    char snapshot[WS_TELEMETRY_SNAPSHOT_BUFFER_LEN];
    size_t snapshotLength;

    if ((millis() - gLastBroadcastTimestamp) < PSU_POLL_INTERVAL_MS)
    {
        return;
    }
    gLastBroadcastTimestamp = millis();

    if (gTelemetryWebSocket.count() == 0U)
    {
        return;
    }

    snapshotLength = buildTelemetrySnapshot(snapshot, sizeof(snapshot));
    if (snapshotLength > 0U)
    {
        gTelemetryWebSocket.textAll(snapshot, snapshotLength);
    }
}
