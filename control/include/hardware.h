/**
 * @file hardware.h
 * @brief Pin, link and tuning constants for the XY-SK60 control bridge.
 *
 * Per control/CLAUDE.md §6: this file is the single source of truth for GPIO/UART wiring and
 * must not be changed without asking. It is included from both C-style modules and Arduino
 * .cpp files, so it only uses stdint.h types and plain #define constants.
 */
#ifndef HARDWARE_H
#define HARDWARE_H

#include <stdint.h>

/** @brief UART2 RX pin (ESP32 Serial2 default), wired to the XY-SK60 Modbus TX. */
#define PSU_UART_RX_PIN         (16U)

/** @brief UART2 TX pin (ESP32 Serial2 default), wired to the XY-SK60 Modbus RX. */
#define PSU_UART_TX_PIN         (17U)

/** @brief Modbus-RTU link speed to the XY-SK60. Factory default is 115200 8N1. */
#define PSU_UART_BAUD_RATE      (115200UL)

/** @brief Modbus slave address of the XY-SK60. Factory default is 1. */
#define PSU_MODBUS_SLAVE_ADDR   (1U)

/** @brief How often the PSU poll/write state machine issues a new routine poll request. */
#define PSU_POLL_INTERVAL_MS    (300U)

/** @brief Per-transaction response timeout before a retry/failure is declared. */
#define PSU_MODBUS_TIMEOUT_MS   (200U)

/** @brief Maximum retries for a single Modbus transaction before it is reported as failed. */
#define PSU_MODBUS_MAX_RETRIES  (3U)

/** @brief Consecutive failed poll cycles before the PSU link is declared down. */
#define PSU_LINK_LOST_THRESHOLD (3U)

/**
 * @brief Highest voltage setpoint this firmware will ever write to V-SET, in volts.
 *
 * Confirmed by the user against the unit's own rated spec (2026-12-02): 36 V. Note this equals
 * the ~36 V DC input rail (see ../spec.md), so as a buck converter the module will not actually
 * reach VOUT=36V in practice (it will visibly sag/dropout approaching the rail) — that is
 * expected behaviour near this ceiling, not a firmware bug.
 */
#define PSU_MAX_V_SET_VOLTS     (36.0f)

/** @brief Lowest voltage setpoint this firmware will ever write to V-SET, in volts. */
#define PSU_MIN_V_SET_VOLTS     (0.0f)

/**
 * @brief Highest current setpoint this firmware will ever write to I-SET, in amps.
 *
 * Confirmed by the user against the unit's own rated spec (2026-12-02): 5 A.
 */
#define PSU_MAX_I_SET_AMPS      (5.0f)

/** @brief Lowest current setpoint this firmware will ever write to I-SET, in amps. */
#define PSU_MIN_I_SET_AMPS      (0.0f)

/** @brief How often the Phase 0/1 bench build logs a telemetry line over gDBG. */
#define PSU_TELEMETRY_LOG_INTERVAL_MS (1000U)

#endif /* HARDWARE_H */
