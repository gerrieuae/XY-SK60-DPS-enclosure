/**
 * @file bleStub.cpp
 * @brief Implementation of the NimBLE flash-footprint measurement stub (see bleStub.h).
 */
#include "bleStub.h"

#include <NimBLEDevice.h>

#include "gprintf.h"
#include "hardware.h"

bool bleStubInit(void)
{
    NimBLEDevice::init(BLE_DEVICE_NAME);

    NimBLEServer *server = NimBLEDevice::createServer();
    if (server == nullptr)
    {
        gDBG("BLE stub: failed to create NimBLE server\n");
        return false;
    }

    NimBLEService *service = server->createService(BLE_STUB_SERVICE_UUID);
    NimBLECharacteristic *characteristic = service->createCharacteristic(
        BLE_STUB_CHARACTERISTIC_UUID,
        NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);

    characteristic->setValue("stub");
    service->start();

    NimBLEAdvertising *advertising = NimBLEDevice::getAdvertising();
    advertising->addServiceUUID(BLE_STUB_SERVICE_UUID);
    advertising->start();

    gDBG("BLE stub advertising as \"%s\"\n", BLE_DEVICE_NAME);
    return true;
}
