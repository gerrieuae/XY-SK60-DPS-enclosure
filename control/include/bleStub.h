/**
 * @file bleStub.h
 * @brief Minimal NimBLE GATT server used only to measure the real flash/RAM footprint of adding
 * BLE to this firmware before the real telemetry/command GATT service is designed.
 *
 * Advertises as BLE_DEVICE_NAME with one placeholder service/characteristic (read + notify, no
 * real data). Superseded once the actual BLE telemetry/command feature is implemented.
 */
#ifndef BLE_STUB_H
#define BLE_STUB_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Starts the NimBLE stack, creates the placeholder GATT service, and begins advertising.
 *
 * Call once from setup(). NimBLE runs its own FreeRTOS host task, so nothing needs to be pumped
 * from loop() for this stub.
 *
 * @return true if the NimBLE stack initialized successfully.
 */
bool bleStubInit(void);

#ifdef __cplusplus
}
#endif

#endif /* BLE_STUB_H */
