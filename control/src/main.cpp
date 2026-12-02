/**
 * @file main.cpp
 * @brief Phase 0-2 bench build: WiFi STA + static web UI skeleton (Phase 2), plus the Modbus
 * master/PSU poll state machine (Phase 0/1) still logging telemetry over gDBG. The web UI has
 * no live data or controls yet - that is the /ws WebSocket work in Phase 3/4
 * (see control/CLAUDE.md §10 roadmap).
 */
#include <Arduino.h>

#include "gprintf.h"
#include "hardware.h"
#include "psuModbus.h"
#include "webServer.h"
#include "wifiSta.h"

static uint32_t gLastTelemetryLogTimestamp = 0U;
static bool gWasLinkOkForTelemetryLog = false;

/**
 * @brief Prints one line of current PSU telemetry over gDBG, or a one-time link-down notice on
 * the transition to down. Deliberately silent on every following call while still down, so an
 * unplugged/stuck PSU does not spam this line once per second forever - see
 * modbusRtuMaster.cpp's matching per-transaction suppression for the same reasoning.
 */
static void logTelemetry(void)
{
    psu_telemetry_t telemetry;

    psuModbusGetTelemetry(&telemetry);

    if (!telemetry.linkOk)
    {
        if (gWasLinkOkForTelemetryLog)
        {
            gDBG("PSU link down - no valid response from slave %u\n", (unsigned)PSU_MODBUS_SLAVE_ADDR);
        }
        gWasLinkOkForTelemetryLog = false;
        return;
    }
    gWasLinkOkForTelemetryLog = true;

    gDBG("VOUT=%.2fV IOUT=%.3fA POWER=%.2fW UIN=%.2fV TIN=%.1fC TEX=%s CVCC=%s PROTECT=%u ONOFF=%u\n",
         telemetry.vOutVolts, telemetry.iOutAmps, telemetry.powerWatts, telemetry.uInVolts,
         telemetry.tInCelsius, telemetry.tExValid ? "valid" : "no-probe",
         (telemetry.cvccMode == PSU_CVCC_MODE_CC) ? "CC" : "CV",
         (unsigned)telemetry.protectCode, (unsigned)telemetry.outputOn);
}

void setup(void)
{
    gprintfInit();
    gDBG("XY-SK60 control bridge - Phase 0-2 bench build starting\n");
    psuModbusInit();
    (void)wifiStaInit();
    (void)webServerInit();
}

void loop(void)
{
    psuModbusProcess();
    wifiStaProcess();

    if ((millis() - gLastTelemetryLogTimestamp) >= PSU_TELEMETRY_LOG_INTERVAL_MS)
    {
        gLastTelemetryLogTimestamp = millis();
        logTelemetry();
    }
}
