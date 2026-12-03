/**
 * @file bleGatt.h
 * @brief Real BLE GATT telemetry/command service, replacing the earlier flash-measurement stub.
 *
 * Runs alongside the WiFi /ws WebSocket (see wsTelemetry.h) as a second, independent transport
 * into the same Modbus write queue (psuModbus.h) - either can be used to view/control the PSU.
 *
 * Both the telemetry and command frames below are fixed-size packed binary structs, not JSON:
 * BLE's default ATT MTU (23 bytes, ~20 usable) is too small for a JSON object, and a client
 * negotiating a larger MTU (standard practice, e.g. Android's requestMtu()) is simpler than
 * relying on it. This struct layout is the shared contract an Android/desktop BLE client must
 * match - see CLAUDE.md §14 for the canonical protocol description.
 */
#ifndef BLE_GATT_H
#define BLE_GATT_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Bit flags packed into ble_telemetry_frame_t::flags.
 */
typedef enum
{
    BLE_TELEMETRY_FLAG_TEX_VALID = (1U << 0), /**< T_EX reading is plausible (probe fitted). */
    BLE_TELEMETRY_FLAG_CVCC_CC   = (1U << 1), /**< Set = constant-current mode; clear = constant-voltage. */
    BLE_TELEMETRY_FLAG_OUTPUT_ON = (1U << 2), /**< Output enabled. */
    BLE_TELEMETRY_FLAG_LOCKED    = (1U << 3), /**< Panel key lock engaged. */
    BLE_TELEMETRY_FLAG_LINK_OK   = (1U << 4)  /**< Modbus link to the XY-SK60 is healthy. */
} ble_telemetry_flag_t;

/**
 * @brief One telemetry snapshot, notified on BLE_TELEMETRY_CHARACTERISTIC_UUID whenever a BLE
 * client is connected, on the same cadence as the WebSocket broadcast (PSU_POLL_INTERVAL_MS).
 *
 * All voltage/current/power/temperature fields use the same raw integer scaling as the XY-SK60's
 * own Modbus registers (see CLAUDE.md §6) - e.g. vOutRaw is volts x100 - so converting back to an
 * engineering-unit float is a single divide, same as the firmware already does for Modbus.
 */
typedef struct __attribute__((packed))
{
    uint16_t vOutRaw;     /**< Output voltage, x100, volts. */
    uint16_t iOutRaw;     /**< Output current, x1000, amps. */
    uint16_t powerRaw;    /**< Output power, x100, watts. */
    uint16_t uInRaw;      /**< Input (supply) voltage, x100, volts. */
    int16_t  tInRaw;      /**< Internal temperature, x10, degrees C. */
    int16_t  tExRaw;      /**< External probe temperature, x10, degrees C; meaningless unless BLE_TELEMETRY_FLAG_TEX_VALID is set. */
    uint16_t vSetRaw;     /**< Voltage setpoint read-back, x100, volts. */
    uint16_t iSetRaw;     /**< Current limit setpoint read-back, x1000, amps. */
    uint8_t  protectCode; /**< psu_protect_code_t value (see psuModbus.h). */
    uint8_t  flags;       /**< Bitfield of ble_telemetry_flag_t values. */
} ble_telemetry_frame_t;

/**
 * @brief Command types accepted by a write to BLE_COMMAND_CHARACTERISTIC_UUID.
 */
typedef enum
{
    BLE_CMD_SET_VSET   = 1, /**< value = desired V-SET, x100, volts. */
    BLE_CMD_SET_ISET   = 2, /**< value = desired I-SET, x1000, amps. */
    BLE_CMD_SET_OUTPUT = 3, /**< value = 0 (off) or 1 (on). */
    BLE_CMD_SET_LOCK   = 4  /**< value = 0 (unlocked) or 1 (locked). */
} ble_command_type_t;

/**
 * @brief One command frame written to BLE_COMMAND_CHARACTERISTIC_UUID. Clamping/validation
 * happens in psuModbus.h exactly as it does for the WebSocket command path - a BLE client is
 * untrusted input too.
 */
typedef struct __attribute__((packed))
{
    uint8_t  cmdType; /**< A ble_command_type_t value; any other value is silently ignored. */
    uint16_t value;   /**< Meaning depends on cmdType - see ble_command_type_t. */
} ble_command_frame_t;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Starts the NimBLE stack, creates the telemetry/command GATT service, and begins
 * advertising. Call once from setup(), after psuModbusInit().
 *
 * @return true if the NimBLE stack initialized successfully.
 */
bool bleGattInit(void);

/**
 * @brief Notifies the current telemetry snapshot to any connected BLE client, at most once every
 * PSU_POLL_INTERVAL_MS and only while at least one client is connected. MUST be called from
 * loop() on every pass; never blocks.
 */
void bleGattProcess(void);

#ifdef __cplusplus
}
#endif

#endif /* BLE_GATT_H */
