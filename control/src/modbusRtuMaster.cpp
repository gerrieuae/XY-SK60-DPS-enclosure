/**
 * @file modbusRtuMaster.cpp
 * @brief Implementation of the minimal non-blocking Modbus-RTU master (see modbusRtuMaster.h).
 */
#include "modbusRtuMaster.h"

#include <Arduino.h>

#include "gprintf.h"
#include "hardware.h"

/** @brief Modbus function code: Read Holding Registers. */
#define MODBUS_FC_READ_HOLDING_REGS   (0x03U)
/** @brief Modbus function code: Write Single Register. */
#define MODBUS_FC_WRITE_SINGLE_REG    (0x06U)
/** @brief Modbus function code: Write Multiple Registers. */
#define MODBUS_FC_WRITE_MULTIPLE_REGS (0x10U)
/** @brief Bit set in the function-code byte of an exception response. */
#define MODBUS_EXCEPTION_FLAG_MASK    (0x80U)
/** @brief Byte length of an exception response: addr, func|0x80, exceptionCode, crcLo, crcHi. */
#define MODBUS_EXCEPTION_FRAME_LENGTH (5U)

/** @brief Request frame header + data + CRC, worst case (write-multiple):
 *  1(addr)+1(func)+2(start)+2(count)+1(byteCount)+2*32(data)+2(crc). */
#define MODBUS_RTU_REQUEST_BUFFER_LEN (9U + (MODBUS_RTU_MAX_REGS_PER_REQUEST * 2U))
/** @brief Response buffer, worst case: 1(addr)+1(func)+1(byteCount)+2*32(data)+2(crc). */
#define MODBUS_RTU_RESPONSE_BUFFER_LEN (5U + (MODBUS_RTU_MAX_REGS_PER_REQUEST * 2U))

/**
 * @brief Internal master state machine states.
 */
typedef enum
{
    MODBUS_MASTER_STATE_IDLE,          /**< No transaction in flight; ready for a new request. */
    MODBUS_MASTER_STATE_AWAIT_RESPONSE /**< Request sent; waiting for bytes or a timeout. */
} modbusMasterState_t;

/**
 * @brief All state for the single in-flight (or idle) transaction.
 */
typedef struct
{
    modbusMasterState_t state;
    uint32_t requestStartTimestamp;
    uint8_t retryCount;

    uint8_t requestFrame[MODBUS_RTU_REQUEST_BUFFER_LEN];
    uint8_t requestFrameLength;

    uint8_t responseBuffer[MODBUS_RTU_RESPONSE_BUFFER_LEN];
    uint8_t responseBytesReceived;
    uint8_t successResponseLength; /**< Expected length on success; restored on every retry. */
    uint8_t expectedResponseLength; /**< Working value; shortened once an exception is detected. */

    uint8_t targetSlaveAddr;
    uint8_t pendingFunctionCode;
    uint8_t pendingNumRegs; /**< 0 for writes; register count for reads. */

    uint16_t pendingWriteAddr;         /**< Write only: register address just sent, to check the echo. */
    uint16_t pendingWriteValueOrCount; /**< Write only: FC06's value, or FC10's register count, to check the echo. */

    modbusRtuMasterCallback_t callback;
    void *userContext;
} modbusMasterContext_t;

static modbusMasterContext_t gModbusCtx;
static uint16_t gParsedRegisters[MODBUS_RTU_MAX_REGS_PER_REQUEST];

/**
 * @brief Set once any response bytes have ever been received since boot/init, meaning the
 * slave has been physically present and talking at least once. While this is still false,
 * timeouts are reported with a single quiet "no hardware connected" notice instead of the
 * full retry sequence - there is nothing diagnostic to say yet about a slave that has never
 * replied even once (most likely: not wired up yet).
 */
static bool gHasEverReceivedReply = false;

/**
 * @brief Set once the single "no hardware connected" notice has been logged, so it is never
 * repeated while gHasEverReceivedReply stays false.
 */
static bool gNeverConnectedNoticeLogged = false;

/**
 * @brief Set once a full retry sequence has already logged its "waiting to connect to
 * hardware" for the current outage (only used once gHasEverReceivedReply is true - a slave
 * that has talked before and then stopped), so a stuck slave does not spam gPSU on every
 * single poll cycle. Cleared the moment any response bytes are received again (see
 * processCompleteResponse()), so the next outage still logs its own sequence once.
 */
static bool gTimeoutLoggingSuppressed = false;

/**
 * @brief Computes the standard Modbus CRC16 (poly 0xA001, init 0xFFFF) over a byte buffer.
 *
 * @param[in] buffer Bytes to checksum.
 * @param[in] length Number of bytes in buffer.
 * @return The 16-bit CRC, with the low byte meant to be transmitted first.
 */
static uint16_t modbusCrc16(const uint8_t *buffer, uint16_t length)
{
    uint16_t crc = 0xFFFFU;
    uint16_t byteIndex;
    uint8_t bitIndex;

    for (byteIndex = 0U; byteIndex < length; byteIndex++)
    {
        crc = (uint16_t)(crc ^ (uint16_t)buffer[byteIndex]);
        for (bitIndex = 0U; bitIndex < 8U; bitIndex++)
        {
            if ((crc & 0x0001U) != 0U)
            {
                crc = (uint16_t)((crc >> 1) ^ 0xA001U);
            }
            else
            {
                crc = (uint16_t)(crc >> 1);
            }
        }
    }
    return crc;
}

/**
 * @brief Discards any stray bytes already sitting in the PSU UART (Serial1) receive buffer.
 *
 * Called before every transmit so a late/duplicate byte from a previous (e.g. timed-out)
 * transaction can never be mistaken for part of the next response.
 */
static void flushStaleResponseBytes(void)
{
    while (Serial1.available() > 0)
    {
        (void)Serial1.read();
    }
}

/**
 * @brief Appends the CRC16 to requestFrame and writes the whole frame out on Serial1.
 *
 * @param[in] frameLengthWithoutCrc Number of meaningful bytes already in requestFrame.
 * @return Total bytes transmitted, including the two CRC bytes.
 */
static uint8_t transmitRequestFrame(uint8_t frameLengthWithoutCrc)
{
    uint16_t crc = modbusCrc16(gModbusCtx.requestFrame, frameLengthWithoutCrc);

    gModbusCtx.requestFrame[frameLengthWithoutCrc] = (uint8_t)(crc & 0xFFU);
    gModbusCtx.requestFrame[frameLengthWithoutCrc + 1U] = (uint8_t)((crc >> 8) & 0xFFU);

    flushStaleResponseBytes();
    Serial1.write(gModbusCtx.requestFrame, (size_t)(frameLengthWithoutCrc + 2U));
    return (uint8_t)(frameLengthWithoutCrc + 2U);
}

/**
 * @brief Arms the state machine to await a response after a request has just been transmitted.
 *
 * @param[in] successResponseLength Expected total response length if the slave does not raise
 *                                   a Modbus exception.
 * @param[in] numRegsForRead        Register count for a pending read (0 for writes).
 * @param[in] slaveAddr             Target slave address, echoed back in the response.
 * @param[in] functionCode          Function code of the request just sent.
 * @param[in] writeRegAddr          Write only: register address just sent, to check the echo
 *                                   against (ignored for a read: numRegsForRead > 0).
 * @param[in] writeValueOrCount     Write only: FC06's value or FC10's register count, to check
 *                                   the echo against (ignored for a read).
 * @param[in] callback              Caller's completion callback (may be NULL).
 * @param[in] userContext           Opaque pointer forwarded to callback.
 */
static void armAwaitResponse(uint8_t successResponseLength,
                              uint8_t numRegsForRead,
                              uint8_t slaveAddr,
                              uint8_t functionCode,
                              uint16_t writeRegAddr,
                              uint16_t writeValueOrCount,
                              modbusRtuMasterCallback_t callback,
                              void *userContext)
{
    gModbusCtx.state = MODBUS_MASTER_STATE_AWAIT_RESPONSE;
    gModbusCtx.requestStartTimestamp = millis();
    gModbusCtx.retryCount = 0U;
    gModbusCtx.responseBytesReceived = 0U;
    gModbusCtx.successResponseLength = successResponseLength;
    gModbusCtx.expectedResponseLength = successResponseLength;
    gModbusCtx.targetSlaveAddr = slaveAddr;
    gModbusCtx.pendingFunctionCode = functionCode;
    gModbusCtx.pendingNumRegs = numRegsForRead;
    gModbusCtx.pendingWriteAddr = writeRegAddr;
    gModbusCtx.pendingWriteValueOrCount = writeValueOrCount;
    gModbusCtx.callback = callback;
    gModbusCtx.userContext = userContext;
}

/**
 * @brief Invokes the pending callback (if any) with the given outcome and clears busy state.
 *
 * @param[in] result        Outcome to report.
 * @param[in] registers     Parsed registers for a successful read, else NULL.
 * @param[in] registerCount Number of entries at registers, else 0.
 */
static void finishTransaction(modbus_result_t result, const uint16_t *registers, uint8_t registerCount)
{
    modbusRtuMasterCallback_t callback = gModbusCtx.callback;
    void *userContext = gModbusCtx.userContext;

    gModbusCtx.state = MODBUS_MASTER_STATE_IDLE;
    gModbusCtx.callback = NULL;
    gModbusCtx.userContext = NULL;

    if (callback != NULL)
    {
        callback(result, registers, registerCount, userContext);
    }
}

/**
 * @brief Re-sends the current request frame for a retry, without disturbing its parameters.
 */
static void retransmitForRetry(void)
{
    gModbusCtx.retryCount++;
    gModbusCtx.responseBytesReceived = 0U;
    gModbusCtx.expectedResponseLength = gModbusCtx.successResponseLength;
    flushStaleResponseBytes();
    Serial1.write(gModbusCtx.requestFrame, (size_t)gModbusCtx.requestFrameLength);
    gModbusCtx.requestStartTimestamp = millis();
}

/**
 * @brief Validates and parses a fully-received response buffer, then finishes the transaction.
 */
static void processCompleteResponse(void)
{
    uint8_t totalLength = gModbusCtx.expectedResponseLength;

    /* Any response bytes at all mean the slave is physically there and talking, even if this
     * particular frame turns out corrupt/unexpected - re-arm the "giving up" log for the next
     * outage instead of staying silent forever. */
    gHasEverReceivedReply = true;
    gTimeoutLoggingSuppressed = false;
    uint16_t receivedCrc;
    uint16_t computedCrc;
    uint8_t functionByte = gModbusCtx.responseBuffer[1];

    receivedCrc = (uint16_t)gModbusCtx.responseBuffer[totalLength - 2U] |
                  (uint16_t)((uint16_t)gModbusCtx.responseBuffer[totalLength - 1U] << 8);
    computedCrc = modbusCrc16(gModbusCtx.responseBuffer, (uint16_t)(totalLength - 2U));

    if (receivedCrc != computedCrc)
    {
        gPSU("Modbus CRC mismatch from slave %u (func 0x%02X)\n",
             (unsigned)gModbusCtx.targetSlaveAddr, (unsigned)gModbusCtx.pendingFunctionCode);
        finishTransaction(MODBUS_RESULT_CRC_ERROR, NULL, 0U);
        return;
    }

    if (gModbusCtx.responseBuffer[0] != gModbusCtx.targetSlaveAddr)
    {
        gPSU("Modbus reply from unexpected slave %u (expected %u)\n",
             (unsigned)gModbusCtx.responseBuffer[0], (unsigned)gModbusCtx.targetSlaveAddr);
        finishTransaction(MODBUS_RESULT_CRC_ERROR, NULL, 0U);
        return;
    }

    if ((functionByte & MODBUS_EXCEPTION_FLAG_MASK) != 0U)
    {
        gPSU("Modbus exception 0x%02X from slave %u (func 0x%02X)\n",
             (unsigned)gModbusCtx.responseBuffer[2], (unsigned)gModbusCtx.targetSlaveAddr,
             (unsigned)gModbusCtx.pendingFunctionCode);
        finishTransaction(MODBUS_RESULT_EXCEPTION, NULL, 0U);
        return;
    }

    if (gModbusCtx.pendingNumRegs > 0U)
    {
        uint8_t regIndex;
        for (regIndex = 0U; regIndex < gModbusCtx.pendingNumRegs; regIndex++)
        {
            uint8_t highByte = gModbusCtx.responseBuffer[3U + (regIndex * 2U)];
            uint8_t lowByte = gModbusCtx.responseBuffer[4U + (regIndex * 2U)];
            gParsedRegisters[regIndex] = (uint16_t)(((uint16_t)highByte << 8) | (uint16_t)lowByte);
        }
        finishTransaction(MODBUS_RESULT_SUCCESS, gParsedRegisters, gModbusCtx.pendingNumRegs);
    }
    else
    {
        /* FC06 echoes back the register address and value it wrote; FC10 echoes the start
         * address and register count (not the values). Either way, bytes 2-3 and 4-5 of the
         * ack must match what was sent, or the slave acted on a different write than ours. */
        uint16_t echoedAddr = (uint16_t)(((uint16_t)gModbusCtx.responseBuffer[2] << 8) |
                                          (uint16_t)gModbusCtx.responseBuffer[3]);
        uint16_t echoedValueOrCount = (uint16_t)(((uint16_t)gModbusCtx.responseBuffer[4] << 8) |
                                                   (uint16_t)gModbusCtx.responseBuffer[5]);

        if ((echoedAddr != gModbusCtx.pendingWriteAddr) ||
            (echoedValueOrCount != gModbusCtx.pendingWriteValueOrCount))
        {
            gPSU("Modbus write echo mismatch from slave %u (func 0x%02X): sent 0x%04X=0x%04X, "
                 "echoed 0x%04X=0x%04X\n",
                 (unsigned)gModbusCtx.targetSlaveAddr, (unsigned)gModbusCtx.pendingFunctionCode,
                 (unsigned)gModbusCtx.pendingWriteAddr, (unsigned)gModbusCtx.pendingWriteValueOrCount,
                 (unsigned)echoedAddr, (unsigned)echoedValueOrCount);
            finishTransaction(MODBUS_RESULT_WRITE_ECHO_MISMATCH, NULL, 0U);
            return;
        }
        finishTransaction(MODBUS_RESULT_SUCCESS, NULL, 0U);
    }
}

void modbusRtuMasterInit(uint8_t rxPin, uint8_t txPin, uint32_t baudRate)
{
    Serial1.begin(baudRate, SERIAL_8N1, rxPin, txPin);
    gModbusCtx.state = MODBUS_MASTER_STATE_IDLE;
    gModbusCtx.callback = NULL;
    gModbusCtx.userContext = NULL;
}

bool modbusRtuMasterIsBusy(void)
{
    return (gModbusCtx.state != MODBUS_MASTER_STATE_IDLE);
}

void modbusRtuMasterProcess(void)
{
    if (gModbusCtx.state != MODBUS_MASTER_STATE_AWAIT_RESPONSE)
    {
        return;
    }

    while ((Serial1.available() > 0) &&
           (gModbusCtx.responseBytesReceived < MODBUS_RTU_RESPONSE_BUFFER_LEN))
    {
        gModbusCtx.responseBuffer[gModbusCtx.responseBytesReceived] = (uint8_t)Serial1.read();
        gModbusCtx.responseBytesReceived++;

        if ((gModbusCtx.responseBytesReceived == 2U) &&
            ((gModbusCtx.responseBuffer[1] & MODBUS_EXCEPTION_FLAG_MASK) != 0U))
        {
            gModbusCtx.expectedResponseLength = MODBUS_EXCEPTION_FRAME_LENGTH;
        }
    }

    if (gModbusCtx.responseBytesReceived >= gModbusCtx.expectedResponseLength)
    {
        processCompleteResponse();
        return;
    }

    if ((millis() - gModbusCtx.requestStartTimestamp) >= PSU_MODBUS_TIMEOUT_MS)
    {
        if (gModbusCtx.retryCount < PSU_MODBUS_MAX_RETRIES)
        {
            if (gHasEverReceivedReply && !gTimeoutLoggingSuppressed)
            {
                gPSU("Modbus timeout, retry %u/%u (slave %u, func 0x%02X)\n",
                     (unsigned)(gModbusCtx.retryCount + 1U), (unsigned)PSU_MODBUS_MAX_RETRIES,
                     (unsigned)gModbusCtx.targetSlaveAddr, (unsigned)gModbusCtx.pendingFunctionCode);
            }
            retransmitForRetry();
        }
        else
        {
            if (!gHasEverReceivedReply)
            {
                if (!gNeverConnectedNoticeLogged)
                {
                    gPSU("No hardware connected (slave %u) - will retry in the background\n",
                         (unsigned)gModbusCtx.targetSlaveAddr);
                    gNeverConnectedNoticeLogged = true;
                }
            }
            else if (!gTimeoutLoggingSuppressed)
            {
                gPSU("Modbus timeout, giving up (slave %u, func 0x%02X) - waiting to connect "
                     "to hardware\n",
                     (unsigned)gModbusCtx.targetSlaveAddr, (unsigned)gModbusCtx.pendingFunctionCode);
                gTimeoutLoggingSuppressed = true;
            }
            finishTransaction(MODBUS_RESULT_TIMEOUT, NULL, 0U);
        }
    }
}

bool modbusRtuMasterReadHoldingRegs(uint8_t slaveAddr,
                                     uint16_t startReg,
                                     uint8_t numRegs,
                                     modbusRtuMasterCallback_t callback,
                                     void *userContext)
{
    uint8_t successResponseLength;

    if (modbusRtuMasterIsBusy())
    {
        return false;
    }
    if ((numRegs == 0U) || (numRegs > MODBUS_RTU_MAX_REGS_PER_REQUEST))
    {
        return false;
    }

    gModbusCtx.requestFrame[0] = slaveAddr;
    gModbusCtx.requestFrame[1] = MODBUS_FC_READ_HOLDING_REGS;
    gModbusCtx.requestFrame[2] = (uint8_t)((startReg >> 8) & 0xFFU);
    gModbusCtx.requestFrame[3] = (uint8_t)(startReg & 0xFFU);
    gModbusCtx.requestFrame[4] = (uint8_t)(((uint16_t)numRegs >> 8) & 0xFFU);
    gModbusCtx.requestFrame[5] = (uint8_t)((uint16_t)numRegs & 0xFFU);

    gModbusCtx.requestFrameLength = transmitRequestFrame(6U);

    successResponseLength = (uint8_t)(3U + ((uint16_t)numRegs * 2U) + 2U);
    armAwaitResponse(successResponseLength, numRegs, slaveAddr, MODBUS_FC_READ_HOLDING_REGS,
                      0U, 0U, callback, userContext);
    return true;
}

bool modbusRtuMasterWriteSingleReg(uint8_t slaveAddr,
                                    uint16_t regAddr,
                                    uint16_t value,
                                    modbusRtuMasterCallback_t callback,
                                    void *userContext)
{
    if (modbusRtuMasterIsBusy())
    {
        return false;
    }

    gModbusCtx.requestFrame[0] = slaveAddr;
    gModbusCtx.requestFrame[1] = MODBUS_FC_WRITE_SINGLE_REG;
    gModbusCtx.requestFrame[2] = (uint8_t)((regAddr >> 8) & 0xFFU);
    gModbusCtx.requestFrame[3] = (uint8_t)(regAddr & 0xFFU);
    gModbusCtx.requestFrame[4] = (uint8_t)((value >> 8) & 0xFFU);
    gModbusCtx.requestFrame[5] = (uint8_t)(value & 0xFFU);

    gModbusCtx.requestFrameLength = transmitRequestFrame(6U);

    armAwaitResponse(8U, 0U, slaveAddr, MODBUS_FC_WRITE_SINGLE_REG, regAddr, value,
                      callback, userContext);
    return true;
}

bool modbusRtuMasterWriteMultipleRegs(uint8_t slaveAddr,
                                       uint16_t startReg,
                                       const uint16_t *values,
                                       uint8_t numRegs,
                                       modbusRtuMasterCallback_t callback,
                                       void *userContext)
{
    uint8_t byteCount;
    uint8_t regIndex;
    uint8_t frameLengthWithoutCrc;

    if (modbusRtuMasterIsBusy())
    {
        return false;
    }
    if ((numRegs == 0U) || (numRegs > MODBUS_RTU_MAX_REGS_PER_REQUEST))
    {
        return false;
    }

    byteCount = (uint8_t)(numRegs * 2U);

    gModbusCtx.requestFrame[0] = slaveAddr;
    gModbusCtx.requestFrame[1] = MODBUS_FC_WRITE_MULTIPLE_REGS;
    gModbusCtx.requestFrame[2] = (uint8_t)((startReg >> 8) & 0xFFU);
    gModbusCtx.requestFrame[3] = (uint8_t)(startReg & 0xFFU);
    gModbusCtx.requestFrame[4] = (uint8_t)(((uint16_t)numRegs >> 8) & 0xFFU);
    gModbusCtx.requestFrame[5] = (uint8_t)((uint16_t)numRegs & 0xFFU);
    gModbusCtx.requestFrame[6] = byteCount;

    for (regIndex = 0U; regIndex < numRegs; regIndex++)
    {
        gModbusCtx.requestFrame[7U + (regIndex * 2U)] = (uint8_t)((values[regIndex] >> 8) & 0xFFU);
        gModbusCtx.requestFrame[8U + (regIndex * 2U)] = (uint8_t)(values[regIndex] & 0xFFU);
    }

    frameLengthWithoutCrc = (uint8_t)(7U + byteCount);
    gModbusCtx.requestFrameLength = transmitRequestFrame(frameLengthWithoutCrc);

    armAwaitResponse(8U, 0U, slaveAddr, MODBUS_FC_WRITE_MULTIPLE_REGS, startReg, (uint16_t)numRegs,
                      callback, userContext);
    return true;
}
