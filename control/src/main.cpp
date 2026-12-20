/**
 * @file main.cpp
 * @brief Phase 0-4 bench build: WiFi STA + static web UI (Phase 2) broadcasting live PSU
 * telemetry over the /ws WebSocket (Phase 3) and accepting setVSet/setISet/setOutput/setLock
 * control commands back over the same socket (Phase 4), on top of the Modbus master/PSU poll
 * state machine (Phase 0/1) which also logs over gDBG. A BLE GATT service (bleGatt) mirrors the
 * same telemetry/commands over Bluetooth, for a future Android/desktop BLE client - see
 * CLAUDE.md §14.
 */
#include <Arduino.h>

#include "bleGatt.h"
#include "gprintf.h"
#include "hardware.h"
#include "psuModbus.h"
#include "webServer.h"
#include "wifiStaLink.h"
#include "wsTelemetry.h"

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
    (void)wsTelemetryInit();
    (void)bleGattInit();
}

void loop(void)
{
    psuModbusProcess();
    wifiStaProcess();
    wsTelemetryProcess();
    bleGattProcess();

    if ((millis() - gLastTelemetryLogTimestamp) >= PSU_TELEMETRY_LOG_INTERVAL_MS)
    {
        gLastTelemetryLogTimestamp = millis();
        logTelemetry();
    }
}
