/**
 * @file bleGatt.cpp
 * @brief Implementation of the real BLE GATT telemetry/command service (see bleGatt.h).
 */
#include "bleGatt.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <math.h>
#include <string.h>

#include "gprintf.h"
#include "hardware.h"
#include "psuModbus.h"

static NimBLEServer *gServer = NULL;
static NimBLECharacteristic *gTelemetryCharacteristic = NULL;
static uint32_t gLastNotifyTimestamp = 0U;

/**
 * @brief Restarts advertising on disconnect, so a new BLE client can always find and connect to
 * this device - NimBLE stops advertising once a client connects and does not resume on its own.
 *
 * Allocated once with `new` at init and never freed, matching the NimBLE-Arduino callback-object
 * pattern (the server owns it for the firmware's entire lifetime - not a leak in practice).
 */
class BleGattServerCallbacks : public NimBLEServerCallbacks
{
public:
    /**
     * @brief Logs a new BLE client connection.
     *
     * @param[in] server The server that received the connection (unused).
     */
    void onConnect(NimBLEServer *server) override
    {
        (void)server;
        gDBG("BLE client connected\n");
    }

    /**
     * @brief Logs the disconnect and resumes advertising for the next client.
     *
     * @param[in] server The server that lost the connection (unused).
     */
    void onDisconnect(NimBLEServer *server) override
    {
        (void)server;
        gDBG("BLE client disconnected - resuming advertising\n");
        NimBLEDevice::getAdvertising()->start();
    }
};

/**
 * @brief Parses one command frame (see bleGatt.h) and dispatches it into the Modbus write queue.
 * A malformed (wrong-size) or unknown-cmdType frame is silently ignored - a BLE client is
 * untrusted input, same as a WebSocket client.
 *
 * @param[in] characteristic The command characteristic that was written.
 */
static void handleCommandWrite(NimBLECharacteristic *characteristic)
{
    NimBLEAttValue attValue = characteristic->getValue();
    ble_command_frame_t frame;

    if (attValue.length() != sizeof(frame))
    {
        return;
    }
    memcpy(&frame, attValue.data(), sizeof(frame));

    switch ((ble_command_type_t)frame.cmdType)
    {
        case BLE_CMD_SET_VSET:
            (void)psuModbusSetVoltage((float)frame.value / 100.0f);
            break;
        case BLE_CMD_SET_ISET:
            (void)psuModbusSetCurrent((float)frame.value / 1000.0f);
            break;
        case BLE_CMD_SET_OUTPUT:
            (void)psuModbusSetOutput(frame.value != 0U);
            break;
        case BLE_CMD_SET_LOCK:
            (void)psuModbusSetLock(frame.value != 0U);
            break;
        default:
            break;
    }
}

/**
 * @brief NimBLE write-callback adapter for the command characteristic (see handleCommandWrite).
 *
 * Allocated once with `new` at init and never freed - same justification as
 * BleGattServerCallbacks above.
 */
class BleGattCommandCallbacks : public NimBLECharacteristicCallbacks
{
public:
    /**
     * @brief Forwards a completed write to handleCommandWrite().
     *
     * @param[in] characteristic The characteristic that was written.
     */
    void onWrite(NimBLECharacteristic *characteristic) override
    {
        handleCommandWrite(characteristic);
    }
};

bool bleGattInit(void)
{
    NimBLEDevice::init(BLE_DEVICE_NAME);

    gServer = NimBLEDevice::createServer();
    if (gServer == NULL)
    {
        gDBG("BLE GATT: failed to create NimBLE server\n");
        return false;
    }
    gServer->setCallbacks(new BleGattServerCallbacks());

    NimBLEService *service = gServer->createService(BLE_SERVICE_UUID);

    gTelemetryCharacteristic = service->createCharacteristic(
        BLE_TELEMETRY_CHARACTERISTIC_UUID,
        NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);

    NimBLECharacteristic *commandCharacteristic = service->createCharacteristic(
        BLE_COMMAND_CHARACTERISTIC_UUID,
        NIMBLE_PROPERTY::WRITE);
    commandCharacteristic->setCallbacks(new BleGattCommandCallbacks());

    service->start();

    NimBLEAdvertising *advertising = NimBLEDevice::getAdvertising();
    advertising->addServiceUUID(BLE_SERVICE_UUID);
    advertising->start();

    gLastNotifyTimestamp = millis();

    gDBG("BLE GATT server advertising as \"%s\"\n", BLE_DEVICE_NAME);
    return true;
}

void bleGattProcess(void)
{
    psu_telemetry_t telemetry;
    ble_telemetry_frame_t frame;

    if ((millis() - gLastNotifyTimestamp) < PSU_POLL_INTERVAL_MS)
    {
        return;
    }
    gLastNotifyTimestamp = millis();

    if ((gServer == NULL) || (gServer->getConnectedCount() == 0U))
    {
        return;
    }

    psuModbusGetTelemetry(&telemetry);

    frame.vOutRaw = (uint16_t)lroundf(telemetry.vOutVolts * 100.0f);
    frame.iOutRaw = (uint16_t)lroundf(telemetry.iOutAmps * 1000.0f);
    frame.powerRaw = (uint16_t)lroundf(telemetry.powerWatts * 100.0f);
    frame.uInRaw = (uint16_t)lroundf(telemetry.uInVolts * 100.0f);
    frame.tInRaw = (int16_t)lroundf(telemetry.tInCelsius * 10.0f);
    frame.tExRaw = (int16_t)lroundf(telemetry.tExCelsius * 10.0f);
    frame.vSetRaw = (uint16_t)lroundf(telemetry.vSetVolts * 100.0f);
    frame.iSetRaw = (uint16_t)lroundf(telemetry.iSetAmps * 1000.0f);
    frame.protectCode = (uint8_t)telemetry.protectCode;

    frame.flags = 0U;
    if (telemetry.tExValid)
    {
        frame.flags |= BLE_TELEMETRY_FLAG_TEX_VALID;
    }
    if (telemetry.cvccMode == PSU_CVCC_MODE_CC)
    {
        frame.flags |= BLE_TELEMETRY_FLAG_CVCC_CC;
    }
    if (telemetry.outputOn)
    {
        frame.flags |= BLE_TELEMETRY_FLAG_OUTPUT_ON;
    }
    if (telemetry.locked)
    {
        frame.flags |= BLE_TELEMETRY_FLAG_LOCKED;
    }
    if (telemetry.linkOk)
    {
        frame.flags |= BLE_TELEMETRY_FLAG_LINK_OK;
    }

    gTelemetryCharacteristic->setValue((uint8_t *)&frame, sizeof(frame));
    gTelemetryCharacteristic->notify();
}
