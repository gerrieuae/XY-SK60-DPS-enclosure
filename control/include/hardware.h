/**
 * @file hardware.h
 * @brief Pin, link and tuning constants for the XY-SK60 control bridge.
 *
 * Per control/CLAUDE.md §6: this file is the single source of truth for GPIO/UART wiring and
 * must not be changed without asking. It is included from both C-style modules and Arduino
 * .cpp files, so it only uses stdint.h types and plain #define constants.
 *
 * Board swapped from the ESP32-WROOM DevKit V1 to an ESP32-C3-DevKitM-1 (2026-12-20, not yet
 * wired to the XY-SK60 on the new board). The C3 has no UART2/Serial2 - only Serial (UART0, the
 * USB debug link) and Serial1 (UART1, used here for the PSU link) - and GPIO16/17 are not even
 * broken out on the DevKitM-1's ESP32-C3-MINI-1 module (reserved for its embedded flash). Pins
 * below are placeholders (free, non-strapping GPIOs on the DevKitM-1) pending the real wiring.
 *
 * Build-verified (2026-12-20) for both the `ESP32` and `ESP32-sim` PlatformIO environments
 * (`pio run -e ESP32` / `pio run -e ESP32-sim`) - compiles and links cleanly against the C3
 * target, no warnings. Not yet verified against real hardware (see above - unwired).
 */
#ifndef HARDWARE_H
#define HARDWARE_H

#include <stdint.h>

/** @brief PSU UART (Serial1) RX pin, wired to the XY-SK60 Modbus TX. Placeholder - not yet wired. */
#define PSU_UART_RX_PIN         (4U)

/** @brief PSU UART (Serial1) TX pin, wired to the XY-SK60 Modbus RX. Placeholder - not yet wired. */
#define PSU_UART_TX_PIN         (5U)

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

/**
 * @brief Home WiFi credentials (WIFI_STA_SSID / WIFI_STA_PASSWORD). This repo is public, so the
 * actual values live in secrets.h, which is gitignored and never committed - copy
 * secrets.h.example to secrets.h and fill in your own network's credentials before building.
 * Anyone already on that network can both view and control the PSU (no further in-app login -
 * see CLAUDE.md §7); that password is the only gate at the network layer.
 */
#include "secrets.h"

/** @brief How often wifiStaProcess() retries WiFi.begin() while disconnected. */
#define WIFI_STA_RECONNECT_INTERVAL_MS (5000U)

/**
 * @brief mDNS hostname the control page is published under, so it stays reachable at a fixed
 * name (http://xy-sk60.local) even if the router hands out a different DHCP address.
 */
#define WIFI_MDNS_HOSTNAME      "xy-sk60"

/** @brief TCP port the HTTP/WebSocket server listens on. */
#define HTTP_SERVER_PORT        (80U)

/**
 * @brief BLE GATT server identity and service/characteristic UUIDs (see bleGatt.h for the frame
 * formats). Randomly generated, not standard Bluetooth SIG UUIDs - fine for a private,
 * non-interoperable GATT profile like this one. This is the canonical set an Android/desktop BLE
 * client must match - see CLAUDE.md §14.
 */
#define BLE_DEVICE_NAME             "XY-SK60-DPS"

/** @brief The one BLE service exposing both characteristics below. */
#define BLE_SERVICE_UUID            "ba90a2e6-508c-4bc3-8cc1-9c9728234bf0"

/** @brief Read + notify: current ble_telemetry_frame_t snapshot. */
#define BLE_TELEMETRY_CHARACTERISTIC_UUID "1fbc867f-e489-46f9-b034-9a0a131a0815"

/** @brief Write-only: one ble_command_frame_t per write. */
#define BLE_COMMAND_CHARACTERISTIC_UUID   "04df8453-c08a-442e-9d04-820cd7fbc168"

#endif /* HARDWARE_H */
