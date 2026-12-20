/**
 * @file modbusRtuMaster.h
 * @brief Minimal non-blocking Modbus-RTU master over a single HardwareSerial link.
 *
 * Deliberately narrow: only function codes 0x03 (read holding registers), 0x06 (write single
 * register) and 0x10 (write multiple registers) against one fixed slave, which is all the
 * XY-SK60 supports. See control/CLAUDE.md §5/§6 for why this is hand-written instead of a
 * third-party Modbus library.
 *
 * Only one transaction may be in flight at a time; modbusRtuMasterProcess() must be called from
 * loop() on every pass. It never blocks: a request either returns immediately (false if the
 * master is already busy or the arguments are invalid) or completes later via the supplied
 * callback, invoked from within modbusRtuMasterProcess().
 */
#ifndef MODBUS_RTU_MASTER_H
#define MODBUS_RTU_MASTER_H

#include <stdbool.h>
#include <stdint.h>

/** @brief Largest register block this master will read or write in one transaction. */
#define MODBUS_RTU_MAX_REGS_PER_REQUEST (32U)

/**
 * @brief Outcome of a completed (or abandoned) Modbus transaction, passed to its callback.
 */
typedef enum
{
    MODBUS_RESULT_SUCCESS = 0,  /**< Response received, address and CRC verified. */
    MODBUS_RESULT_TIMEOUT,      /**< No valid response within the retry budget. */
    MODBUS_RESULT_CRC_ERROR,    /**< Response received but its CRC did not match. */
    MODBUS_RESULT_EXCEPTION,    /**< Slave returned a Modbus exception response. */
    MODBUS_RESULT_WRITE_ECHO_MISMATCH, /**< Write ack's echoed address/value did not match what was sent. */
    MODBUS_RESULT_BUSY,         /**< Rejected: another transaction was already in flight. */
    MODBUS_RESULT_BAD_ARGS      /**< Rejected: register count out of range. */
} modbus_result_t;

/**
 * @brief Callback invoked once a transaction finishes.
 *
 * @param[in] result        Outcome of the transaction.
 * @param[in] registers     For a successful read, pointer to registerCount parsed register
 *                           values (big-endian register order, as returned by the slave);
 *                           NULL for writes or any non-success result.
 * @param[in] registerCount Number of entries valid at registers; 0 for writes or failures.
 * @param[in] userContext   Opaque pointer passed back unchanged from the originating request.
 */
typedef void (*modbusRtuMasterCallback_t)(modbus_result_t result,
                                           const uint16_t *registers,
                                           uint8_t registerCount,
                                           void *userContext);

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Starts Serial1 (the PSU UART) at the given baud rate/pins and resets the master state
 * machine.
 *
 * @param[in] rxPin    GPIO wired to the slave's Modbus TX line.
 * @param[in] txPin    GPIO wired to the slave's Modbus RX line.
 * @param[in] baudRate Link speed, e.g. 115200.
 */
void modbusRtuMasterInit(uint8_t rxPin, uint8_t txPin, uint32_t baudRate);

/**
 * @brief Pumps the master state machine: reads any available response bytes, detects timeouts,
 * retries, and invokes the pending callback once a transaction finishes. Never blocks.
 *
 * MUST be called from loop() on every pass while a transaction may be outstanding.
 */
void modbusRtuMasterProcess(void);

/**
 * @brief Reports whether a transaction is currently in flight.
 *
 * @return true if modbusRtuMasterProcess() is still waiting on a response/retry.
 */
bool modbusRtuMasterIsBusy(void);

/**
 * @brief Starts a Read Holding Registers (function 0x03) transaction.
 *
 * @param[in] slaveAddr   Modbus slave address to query.
 * @param[in] startReg    First register address to read.
 * @param[in] numRegs     Number of consecutive registers to read (1..MODBUS_RTU_MAX_REGS_PER_REQUEST).
 * @param[in] callback    Invoked when the transaction finishes; may be NULL to discard the result.
 * @param[in] userContext Opaque pointer passed back to callback unchanged.
 * @return true if the request was accepted and is now in flight; false if the master was busy
 *         or numRegs was out of range (callback is not invoked in that case).
 */
bool modbusRtuMasterReadHoldingRegs(uint8_t slaveAddr,
                                     uint16_t startReg,
                                     uint8_t numRegs,
                                     modbusRtuMasterCallback_t callback,
                                     void *userContext);

/**
 * @brief Starts a Write Single Register (function 0x06) transaction.
 *
 * @param[in] slaveAddr   Modbus slave address to write to.
 * @param[in] regAddr     Register address to write.
 * @param[in] value       16-bit value to write.
 * @param[in] callback    Invoked when the transaction finishes; may be NULL to discard the result.
 * @param[in] userContext Opaque pointer passed back to callback unchanged.
 * @return true if the request was accepted and is now in flight; false if the master was busy.
 */
bool modbusRtuMasterWriteSingleReg(uint8_t slaveAddr,
                                    uint16_t regAddr,
                                    uint16_t value,
                                    modbusRtuMasterCallback_t callback,
                                    void *userContext);

/**
 * @brief Starts a Write Multiple Registers (function 0x10) transaction.
 *
 * @param[in] slaveAddr   Modbus slave address to write to.
 * @param[in] startReg    First register address to write.
 * @param[in] values      Array of numRegs values to write, in register order.
 * @param[in] numRegs     Number of consecutive registers to write (1..MODBUS_RTU_MAX_REGS_PER_REQUEST).
 * @param[in] callback    Invoked when the transaction finishes; may be NULL to discard the result.
 * @param[in] userContext Opaque pointer passed back to callback unchanged.
 * @return true if the request was accepted and is now in flight; false if the master was busy
 *         or numRegs was out of range (callback is not invoked in that case).
 */
bool modbusRtuMasterWriteMultipleRegs(uint8_t slaveAddr,
                                       uint16_t startReg,
                                       const uint16_t *values,
                                       uint8_t numRegs,
                                       modbusRtuMasterCallback_t callback,
                                       void *userContext);

#ifdef __cplusplus
}
#endif

#endif /* MODBUS_RTU_MASTER_H */
