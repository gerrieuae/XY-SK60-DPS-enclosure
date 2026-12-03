/**
 * @file psuModbus.cpp
 * @brief Implementation of the XY-SK60 poll/write state machine (see psuModbus.h).
 *
 * Build with -D NO_MODBUS_HARDWARE (see the "ESP32-sim" platformio.ini environment) to replace
 * the real Modbus transport with a simple in-memory simulation, so the WiFi/WebSocket/BLE/web UI
 * layers above this module can be exercised end-to-end with no XY-SK60 or cable connected. The
 * public API (psuModbusGetTelemetry, psuModbusSetVoltage/Current/Output/Lock, ...) behaves
 * identically either way - nothing above this file needs to know which mode is active.
 */
#include "psuModbus.h"

#include <Arduino.h>
#include <math.h>

#include "gprintf.h"
#include "hardware.h"
#include "modbusRtuMaster.h"

/**
 * @brief One pending-write slot: a setpoint not yet sent to the slave.
 */
typedef struct
{
    bool pending;
    uint16_t rawValue;
} psuPendingWrite_t;

static psu_telemetry_t gTelemetry;
static uint32_t gLastPollTimestamp;
static uint8_t gConsecutiveFailures;

static psuPendingWrite_t gPendingOutputWrite;
static psuPendingWrite_t gPendingVSetWrite;
static psuPendingWrite_t gPendingISetWrite;
static psuPendingWrite_t gPendingLockWrite;

/**
 * @brief Clamps a float into [minValue, maxValue].
 *
 * @param[in] value    Value to clamp.
 * @param[in] minValue Lower bound.
 * @param[in] maxValue Upper bound.
 * @return The clamped value.
 */
static float clampFloat(float value, float minValue, float maxValue)
{
    if (value < minValue)
    {
        return minValue;
    }
    if (value > maxValue)
    {
        return maxValue;
    }
    return value;
}

#ifndef NO_MODBUS_HARDWARE

/**
 * @brief Callback for the routine telemetry poll (PSU_REG_V_SET..PSU_REG_ONOFF block read).
 *
 * @param[in] result        Transaction outcome.
 * @param[in] registers     Parsed registers on success, else NULL.
 * @param[in] registerCount Number of entries at registers, else 0.
 * @param[in] userContext   Unused.
 */
static void onPollComplete(modbus_result_t result,
                            const uint16_t *registers,
                            uint8_t registerCount,
                            void *userContext)
{
    (void)userContext;

    if ((result == MODBUS_RESULT_SUCCESS) && (registerCount == PSU_POLL_REG_COUNT))
    {
        bool wasLinkOk = gTelemetry.linkOk;

        gTelemetry.vSetVolts = (float)registers[0] / 100.0f;
        gTelemetry.iSetAmps = (float)registers[1] / 1000.0f;
        gTelemetry.vOutVolts = (float)registers[2] / 100.0f;
        gTelemetry.iOutAmps = (float)registers[3] / 1000.0f;
        gTelemetry.powerWatts = (float)registers[4] / 100.0f;
        gTelemetry.uInVolts = (float)registers[5] / 100.0f;
        gTelemetry.tInCelsius = (float)registers[13] / 10.0f;

        /* Heuristic: a raw reading of exactly 0 is treated as "no probe fitted" rather than a
         * genuine 0.0 degree reading. Revisit once the real 10k NTC probe is attached
         * (control/CLAUDE.md Phase 7) - this will misread a true 0 C reading as "no probe". */
        gTelemetry.tExValid = (registers[14] != 0U);
        gTelemetry.tExCelsius = (float)registers[14] / 10.0f;

        gTelemetry.locked = (registers[15] != 0U);
        gTelemetry.protectCode = (psu_protect_code_t)registers[16];
        gTelemetry.cvccMode = (registers[17] != 0U) ? PSU_CVCC_MODE_CC : PSU_CVCC_MODE_CV;
        gTelemetry.outputOn = (registers[18] != 0U);

        gConsecutiveFailures = 0U;
        gTelemetry.linkOk = true;

        if (!wasLinkOk)
        {
            gPSU("PSU link restored (slave %u)\n", (unsigned)PSU_MODBUS_SLAVE_ADDR);
        }
    }
    else
    {
        bool wasLinkOk = gTelemetry.linkOk;

        if (gConsecutiveFailures < 0xFFU)
        {
            gConsecutiveFailures++;
        }
        if (gConsecutiveFailures >= PSU_LINK_LOST_THRESHOLD)
        {
            gTelemetry.linkOk = false;
        }
        if (wasLinkOk && !gTelemetry.linkOk)
        {
            gPSU("PSU link lost after %u consecutive failed polls (slave %u)\n",
                 (unsigned)gConsecutiveFailures, (unsigned)PSU_MODBUS_SLAVE_ADDR);
        }
    }
}

/**
 * @brief Callback for a queued ONOFF write.
 */
static void onOutputWriteComplete(modbus_result_t result,
                                   const uint16_t *registers,
                                   uint8_t registerCount,
                                   void *userContext)
{
    (void)registers;
    (void)registerCount;
    (void)userContext;
    if (result != MODBUS_RESULT_SUCCESS)
    {
        gPSU("ONOFF write failed, result=%d\n", (int)result);
    }
}

/**
 * @brief Callback for a queued V-SET write.
 */
static void onVSetWriteComplete(modbus_result_t result,
                                 const uint16_t *registers,
                                 uint8_t registerCount,
                                 void *userContext)
{
    (void)registers;
    (void)registerCount;
    (void)userContext;
    if (result != MODBUS_RESULT_SUCCESS)
    {
        gPSU("V-SET write failed, result=%d\n", (int)result);
    }
}

/**
 * @brief Callback for a queued I-SET write.
 */
static void onISetWriteComplete(modbus_result_t result,
                                 const uint16_t *registers,
                                 uint8_t registerCount,
                                 void *userContext)
{
    (void)registers;
    (void)registerCount;
    (void)userContext;
    if (result != MODBUS_RESULT_SUCCESS)
    {
        gPSU("I-SET write failed, result=%d\n", (int)result);
    }
}

/**
 * @brief Callback for a queued LOCK write.
 */
static void onLockWriteComplete(modbus_result_t result,
                                 const uint16_t *registers,
                                 uint8_t registerCount,
                                 void *userContext)
{
    (void)registers;
    (void)registerCount;
    (void)userContext;
    if (result != MODBUS_RESULT_SUCCESS)
    {
        gPSU("LOCK write failed, result=%d\n", (int)result);
    }
}

/**
 * @brief Sends the highest-priority pending write, if any, and clears its pending flag.
 *
 * Priority order: output on/off first (safety-relevant), then voltage, then current, then the
 * panel key-lock (cosmetic, lowest priority). Only one write is sent per call; remaining
 * pending writes wait for the next free transaction slot.
 *
 * @return true if a write was dispatched this call.
 */
static bool dispatchPendingWrite(void)
{
    if (gPendingOutputWrite.pending)
    {
        gPendingOutputWrite.pending = false;
        return modbusRtuMasterWriteSingleReg(PSU_MODBUS_SLAVE_ADDR, (uint16_t)PSU_REG_ONOFF,
                                              gPendingOutputWrite.rawValue, onOutputWriteComplete, NULL);
    }
    if (gPendingVSetWrite.pending)
    {
        gPendingVSetWrite.pending = false;
        return modbusRtuMasterWriteSingleReg(PSU_MODBUS_SLAVE_ADDR, (uint16_t)PSU_REG_V_SET,
                                              gPendingVSetWrite.rawValue, onVSetWriteComplete, NULL);
    }
    if (gPendingISetWrite.pending)
    {
        gPendingISetWrite.pending = false;
        return modbusRtuMasterWriteSingleReg(PSU_MODBUS_SLAVE_ADDR, (uint16_t)PSU_REG_I_SET,
                                              gPendingISetWrite.rawValue, onISetWriteComplete, NULL);
    }
    if (gPendingLockWrite.pending)
    {
        gPendingLockWrite.pending = false;
        return modbusRtuMasterWriteSingleReg(PSU_MODBUS_SLAVE_ADDR, (uint16_t)PSU_REG_LOCK,
                                              gPendingLockWrite.rawValue, onLockWriteComplete, NULL);
    }
    return false;
}

/**
 * @brief Starts a routine telemetry poll if PSU_POLL_INTERVAL_MS has elapsed since the last one.
 */
static void dispatchPollIfDue(void)
{
    if ((millis() - gLastPollTimestamp) < PSU_POLL_INTERVAL_MS)
    {
        return;
    }
    gLastPollTimestamp = millis();
    (void)modbusRtuMasterReadHoldingRegs(PSU_MODBUS_SLAVE_ADDR, (uint16_t)PSU_POLL_START_REG,
                                          PSU_POLL_REG_COUNT, onPollComplete, NULL);
}

#else /* NO_MODBUS_HARDWARE */

/** @brief Fake resistive load the simulation pretends is attached to the output, in ohms. */
#define SIM_LOAD_RESISTANCE_OHMS (10.0f)

/**
 * @brief Applies any pending setpoint writes directly to the simulated telemetry, in place of
 * sending them to a real slave. Mirrors dispatchPendingWrite()'s effect once a real write would
 * have succeeded and the next poll had read it back.
 */
static void simulateApplyPendingWrites(void)
{
    if (gPendingOutputWrite.pending)
    {
        gTelemetry.outputOn = (gPendingOutputWrite.rawValue != 0U);
        gPendingOutputWrite.pending = false;
    }
    if (gPendingVSetWrite.pending)
    {
        gTelemetry.vSetVolts = (float)gPendingVSetWrite.rawValue / 100.0f;
        gPendingVSetWrite.pending = false;
    }
    if (gPendingISetWrite.pending)
    {
        gTelemetry.iSetAmps = (float)gPendingISetWrite.rawValue / 1000.0f;
        gPendingISetWrite.pending = false;
    }
    if (gPendingLockWrite.pending)
    {
        gTelemetry.locked = (gPendingLockWrite.rawValue != 0U);
        gPendingLockWrite.pending = false;
    }
}

/**
 * @brief Recomputes simulated VOUT/IOUT/POWER/CVCC against a fake resistive load
 * (SIM_LOAD_RESISTANCE_OHMS), so raising I-SET past what V-SET would otherwise draw visibly
 * switches the simulation into constant-current mode, same as the real unit would.
 */
static void simulateUpdateTelemetry(void)
{
    if (gTelemetry.outputOn)
    {
        float desiredCurrent = gTelemetry.vSetVolts / SIM_LOAD_RESISTANCE_OHMS;

        if (desiredCurrent <= gTelemetry.iSetAmps)
        {
            gTelemetry.cvccMode = PSU_CVCC_MODE_CV;
            gTelemetry.vOutVolts = gTelemetry.vSetVolts;
            gTelemetry.iOutAmps = desiredCurrent;
        }
        else
        {
            gTelemetry.cvccMode = PSU_CVCC_MODE_CC;
            gTelemetry.iOutAmps = gTelemetry.iSetAmps;
            gTelemetry.vOutVolts = gTelemetry.iSetAmps * SIM_LOAD_RESISTANCE_OHMS;
        }
        gTelemetry.powerWatts = gTelemetry.vOutVolts * gTelemetry.iOutAmps;
    }
    else
    {
        gTelemetry.cvccMode = PSU_CVCC_MODE_CV;
        gTelemetry.vOutVolts = 0.0f;
        gTelemetry.iOutAmps = 0.0f;
        gTelemetry.powerWatts = 0.0f;
    }

    gTelemetry.uInVolts = 36.0f;
    gTelemetry.tInCelsius = 28.0f + (2.0f * sinf((float)millis() / 5000.0f));
    gTelemetry.tExValid = false;
    gTelemetry.protectCode = PSU_PROTECT_NORMAL;
    gTelemetry.linkOk = true;
}

#endif /* NO_MODBUS_HARDWARE */

void psuModbusInit(void)
{
#ifndef NO_MODBUS_HARDWARE
    modbusRtuMasterInit((uint8_t)PSU_UART_RX_PIN, (uint8_t)PSU_UART_TX_PIN, PSU_UART_BAUD_RATE);
#else
    gDBG("NO_MODBUS_HARDWARE: simulating the PSU, no real Modbus link\n");
#endif

    gTelemetry.vSetVolts = 0.0f;
    gTelemetry.iSetAmps = 0.0f;
    gTelemetry.vOutVolts = 0.0f;
    gTelemetry.iOutAmps = 0.0f;
    gTelemetry.powerWatts = 0.0f;
    gTelemetry.uInVolts = 0.0f;
    gTelemetry.tInCelsius = 0.0f;
    gTelemetry.tExCelsius = 0.0f;
    gTelemetry.tExValid = false;
    gTelemetry.locked = false;
    gTelemetry.protectCode = PSU_PROTECT_NORMAL;
    gTelemetry.cvccMode = PSU_CVCC_MODE_CV;
    gTelemetry.outputOn = false;
    gTelemetry.linkOk = false;

    gConsecutiveFailures = 0U;
    gLastPollTimestamp = millis() - PSU_POLL_INTERVAL_MS;

    gPendingOutputWrite.pending = false;
    gPendingVSetWrite.pending = false;
    gPendingISetWrite.pending = false;
    gPendingLockWrite.pending = false;
}

void psuModbusProcess(void)
{
#ifndef NO_MODBUS_HARDWARE
    modbusRtuMasterProcess();

    if (modbusRtuMasterIsBusy())
    {
        return;
    }
    if (dispatchPendingWrite())
    {
        return;
    }
    dispatchPollIfDue();
#else
    if ((millis() - gLastPollTimestamp) < PSU_POLL_INTERVAL_MS)
    {
        return;
    }
    gLastPollTimestamp = millis();

    simulateApplyPendingWrites();
    simulateUpdateTelemetry();
#endif
}

void psuModbusGetTelemetry(psu_telemetry_t *outTelemetry)
{
    if (outTelemetry != NULL)
    {
        *outTelemetry = gTelemetry;
    }
}

bool psuModbusIsLinkOk(void)
{
    return gTelemetry.linkOk;
}

bool psuModbusSetVoltage(float volts)
{
    float clampedVolts;

    if (isnan(volts) || isinf(volts))
    {
        return false;
    }
    clampedVolts = clampFloat(volts, PSU_MIN_V_SET_VOLTS, PSU_MAX_V_SET_VOLTS);

    gPendingVSetWrite.rawValue = (uint16_t)lroundf(clampedVolts * 100.0f);
    gPendingVSetWrite.pending = true;
    return true;
}

bool psuModbusSetCurrent(float amps)
{
    float clampedAmps;

    if (isnan(amps) || isinf(amps))
    {
        return false;
    }
    clampedAmps = clampFloat(amps, PSU_MIN_I_SET_AMPS, PSU_MAX_I_SET_AMPS);

    gPendingISetWrite.rawValue = (uint16_t)lroundf(clampedAmps * 1000.0f);
    gPendingISetWrite.pending = true;
    return true;
}

bool psuModbusSetOutput(bool outputOn)
{
    gPendingOutputWrite.rawValue = outputOn ? 1U : 0U;
    gPendingOutputWrite.pending = true;
    return true;
}

bool psuModbusSetLock(bool locked)
{
    gPendingLockWrite.rawValue = locked ? 1U : 0U;
    gPendingLockWrite.pending = true;
    return true;
}
