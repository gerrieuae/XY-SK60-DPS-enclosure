/**
 * @file psuModbus.h
 * @brief XY-SK60 register map, polling/write state machine and telemetry snapshot.
 *
 * Built on top of modbusRtuMaster.h. See control/CLAUDE.md §6 for the full register map and
 * ../docs/XY-SK60_Modbus_Protocol.pdf for the vendor datasheet.
 */
#ifndef PSU_MODBUS_H
#define PSU_MODBUS_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief XY-SK60 holding register addresses used by this firmware (see CLAUDE.md §6 table).
 */
typedef enum
{
    PSU_REG_V_SET  = 0x0000, /**< Output voltage setpoint, x100, volts, R/W. */
    PSU_REG_I_SET  = 0x0001, /**< Output current limit setpoint, x1000, amps, R/W. */
    PSU_REG_VOUT   = 0x0002, /**< Output voltage, measured, x100, volts, R. */
    PSU_REG_IOUT   = 0x0003, /**< Output current, measured, x1000, amps, R. */
    PSU_REG_POWER  = 0x0004, /**< Output power, x100, watts, R. */
    PSU_REG_UIN    = 0x0005, /**< Input (supply) voltage, x100, volts, R. */
    PSU_REG_T_IN   = 0x000D, /**< Internal temperature, x10, degrees, R. */
    PSU_REG_T_EX   = 0x000E, /**< External 10k NTC probe temperature, x10, degrees, R. Not yet fitted. */
    PSU_REG_LOCK   = 0x000F, /**< Panel key lock: 0 unlocked, 1 locked, R/W. */
    PSU_REG_PROTECT = 0x0010, /**< Protection/alarm code: 0 normal, see psu_protect_code_t, R. */
    PSU_REG_CVCC   = 0x0011, /**< 0 = constant voltage, 1 = constant current, R. */
    PSU_REG_ONOFF  = 0x0012  /**< Output enable: 0 off, 1 on, R/W. */
} psu_register_addr_t;

/** @brief First register of the single block read every poll cycle (V-SET..ONOFF inclusive). */
#define PSU_POLL_START_REG (PSU_REG_V_SET)
/** @brief Number of consecutive registers covered by that block read. */
#define PSU_POLL_REG_COUNT (19U)

/**
 * @brief Decoded XY-SK60 protection/alarm codes (PROTECT register), per the vendor datasheet.
 */
typedef enum
{
    PSU_PROTECT_NORMAL = 0,  /**< No active protection/alarm. */
    PSU_PROTECT_OVP    = 1,  /**< Over-voltage protection. */
    PSU_PROTECT_OCP    = 2,  /**< Over-current protection. */
    PSU_PROTECT_OPP    = 3,  /**< Over-power protection. */
    PSU_PROTECT_LVP    = 4,  /**< Input under-voltage protection. */
    PSU_PROTECT_OAH    = 5,  /**< Maximum output capacity (Ah) reached. */
    PSU_PROTECT_OHP    = 6,  /**< Maximum output duration (hours) reached. */
    PSU_PROTECT_OTP    = 7,  /**< Over-temperature protection. */
    PSU_PROTECT_OEP    = 8,  /**< No-output-current protection. */
    PSU_PROTECT_OWH    = 9,  /**< Maximum output energy (Wh) reached. */
    PSU_PROTECT_ICP    = 10, /**< Maximum input current protection. */
    PSU_PROTECT_ETP    = 11  /**< External temperature protection. */
} psu_protect_code_t;

/**
 * @brief Constant-voltage/constant-current mode (CVCC register).
 */
typedef enum
{
    PSU_CVCC_MODE_CV = 0, /**< Operating in constant voltage mode. */
    PSU_CVCC_MODE_CC = 1  /**< Operating in constant current mode. */
} psu_cvcc_mode_t;

/**
 * @brief Latest known PSU telemetry, as scaled engineering-unit values.
 */
typedef struct
{
    float vSetVolts;        /**< Last read-back voltage setpoint, volts. */
    float iSetAmps;         /**< Last read-back current limit setpoint, amps. */
    float vOutVolts;        /**< Measured output voltage, volts. */
    float iOutAmps;         /**< Measured output current, amps. */
    float powerWatts;       /**< Measured output power, watts. */
    float uInVolts;         /**< Measured input (supply) voltage, volts. */
    float tInCelsius;       /**< Internal temperature, degrees C (per raw units/decimals). */
    float tExCelsius;       /**< External probe temperature; meaningless unless tExValid. */
    bool tExValid;          /**< false while no plausible T_EX reading has been seen (no probe fitted). */
    bool locked;            /**< Panel key lock state. */
    psu_protect_code_t protectCode; /**< Current protection/alarm code. */
    psu_cvcc_mode_t cvccMode;       /**< Current CV/CC operating mode. */
    bool outputOn;           /**< Output enable state. */
    bool linkOk;             /**< false once PSU_LINK_LOST_THRESHOLD consecutive polls have failed. */
} psu_telemetry_t;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initializes the Modbus transport and resets the PSU poll/write state machine.
 *
 * Call once from setup().
 */
void psuModbusInit(void);

/**
 * @brief Pumps the Modbus transport and the PSU poll/write state machine. Issues at most one
 * new Modbus transaction per call; never blocks. MUST be called from loop() on every pass.
 */
void psuModbusProcess(void);

/**
 * @brief Copies the latest telemetry snapshot out.
 *
 * @param[out] outTelemetry Destination for the current telemetry values.
 */
void psuModbusGetTelemetry(psu_telemetry_t *outTelemetry);

/**
 * @brief Reports whether the PSU link is currently considered healthy.
 *
 * @return true if recent poll cycles have succeeded.
 */
bool psuModbusIsLinkOk(void);

/**
 * @brief Queues a new output voltage setpoint to be written on the next free transaction slot.
 *
 * The value is clamped to [PSU_MIN_V_SET_VOLTS, PSU_MAX_V_SET_VOLTS] before being queued. A
 * second call before the first is sent overwrites the pending value (last write wins).
 *
 * @param[in] volts Desired V-SET value in volts.
 * @return true if the request was valid and queued; false if volts was NaN/Inf.
 */
bool psuModbusSetVoltage(float volts);

/**
 * @brief Queues a new current limit setpoint to be written on the next free transaction slot.
 *
 * The value is clamped to [PSU_MIN_I_SET_AMPS, PSU_MAX_I_SET_AMPS] before being queued. A
 * second call before the first is sent overwrites the pending value (last write wins).
 *
 * @param[in] amps Desired I-SET value in amps.
 * @return true if the request was valid and queued; false if amps was NaN/Inf.
 */
bool psuModbusSetCurrent(float amps);

/**
 * @brief Queues a new output on/off state to be written on the next free transaction slot.
 *
 * @param[in] outputOn Desired ONOFF state.
 * @return Always true.
 */
bool psuModbusSetOutput(bool outputOn);

/**
 * @brief Queues a new panel key-lock state to be written on the next free transaction slot.
 *
 * @param[in] locked Desired LOCK state (true = panel buttons locked).
 * @return Always true.
 */
bool psuModbusSetLock(bool locked);

#ifdef __cplusplus
}
#endif

#endif /* PSU_MODBUS_H */
