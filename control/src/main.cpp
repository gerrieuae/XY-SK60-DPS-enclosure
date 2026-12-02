/**
 * @file main.cpp
 * @brief Phase 0/1 bench build: pumps the Modbus master + PSU poll state machine and logs
 * telemetry over gDBG. No WiFi/web/WebSocket code yet (see control/CLAUDE.md §10 roadmap).
 */
#include <Arduino.h>

#include "gprintf.h"
#include "hardware.h"
#include "psuModbus.h"

static uint32_t gLastTelemetryLogTimestamp = 0U;

/**
 * @brief Prints one line of current PSU telemetry (or a link-down notice) over gDBG.
 */
static void logTelemetry(void)
{
    psu_telemetry_t telemetry;

    psuModbusGetTelemetry(&telemetry);

    if (!telemetry.linkOk)
    {
        gDBG("PSU link down - no valid response from slave %u\n", (unsigned)PSU_MODBUS_SLAVE_ADDR);
        return;
    }

    gDBG("VOUT=%.2fV IOUT=%.3fA POWER=%.2fW UIN=%.2fV TIN=%.1fC TEX=%s CVCC=%s PROTECT=%u ONOFF=%u\n",
         telemetry.vOutVolts, telemetry.iOutAmps, telemetry.powerWatts, telemetry.uInVolts,
         telemetry.tInCelsius, telemetry.tExValid ? "valid" : "no-probe",
         (telemetry.cvccMode == PSU_CVCC_MODE_CC) ? "CC" : "CV",
         (unsigned)telemetry.protectCode, (unsigned)telemetry.outputOn);
}

void setup(void)
{
    gprintfInit();
    gDBG("XY-SK60 control bridge - Phase 0/1 bench build starting\n");
    psuModbusInit();
}

void loop(void)
{
    psuModbusProcess();

    if ((millis() - gLastTelemetryLogTimestamp) >= PSU_TELEMETRY_LOG_INTERVAL_MS)
    {
        gLastTelemetryLogTimestamp = millis();
        logTelemetry();
    }
}
