#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEHIDDevice.h>
#include <BLESecurity.h>
#include <esp_system.h>
#include <atomic>
#include "keyboard.h"

namespace {
uint8_t reportMap[] = {
    // Keyboard input: modifier, reserved byte, and six key usages.
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x75, 0x08, 0x95, 0x01, 0x81, 0x01,
    // Include keyboard-page volume usages through 0x81.
    0x05, 0x07, 0x19, 0x00, 0x29, 0x81, 0x15, 0x00, 0x26, 0x81, 0x00,
    0x75, 0x08, 0x95, 0x06, 0x81, 0x00, 0xC0,
};

BLECharacteristic *keyInput;
std::atomic<bool> encrypted{false};
std::atomic<bool> subscribed{false};

class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *) override {
    encrypted = false;
    subscribed = false;
    Serial.println("BLE client connected");
  }

  void onDisconnect(BLEServer *) override {
    encrypted = false;
    subscribed = false;
    BLEDevice::startAdvertising();
    Serial.println("BLE disconnected; advertising");
  }
};

class SecurityCallbacks : public BLESecurityCallbacks {
  bool onSecurityRequest() override { return true; }
  void onAuthenticationComplete(ble_gap_conn_desc *connection, int status) override {
    encrypted = status == 0 && connection->sec_state.encrypted;
    Serial.printf("[%lu] BLE security status=0x%04x encrypted=%d bonded=%d\n",
                  millis(), status, connection->sec_state.encrypted,
                  connection->sec_state.bonded);
  }
};

class ReportCallbacks : public BLECharacteristicCallbacks {
  void onSubscribe(BLECharacteristic *, ble_gap_conn_desc *,
                   uint16_t subscription) override {
    subscribed = (subscription & 1u) != 0;
    Serial.printf("[%lu] BLE keyboard subscription=0x%04x\n", millis(), subscription);
  }
};

int logGapEvent(ble_gap_event *event, void *) {
  if (event->type == BLE_GAP_EVENT_DISCONNECT) {
    Serial.printf("[%lu] BLE disconnect reason=0x%04x\n", millis(),
                  event->disconnect.reason);
  }
  return 0;
}

ServerCallbacks serverCallbacks;
SecurityCallbacks securityCallbacks;
ReportCallbacks reportCallbacks;
}

void keyboard::begin(const char *name) {
  Serial.printf("[%lu] Boot reset_reason=%d\n", millis(), esp_reset_reason());
  BLEDevice::init(name);
  BLEDevice::setCustomGapHandler(logGapEvent);
  BLESecurity::setCapability(ESP_IO_CAP_NONE);
  BLESecurity::setAuthenticationMode(true, false, true);
  BLESecurity::setForceAuthentication(true);
  BLEDevice::setSecurityCallbacks(&securityCallbacks);

  BLEServer *server = BLEDevice::createServer();
  server->setCallbacks(&serverCallbacks);
  auto *hid = new BLEHIDDevice(server);
  hid->manufacturer()->setValue("MyKey");
  hid->hidInfo(0, 0x02);
  hid->reportMap(reportMap, sizeof(reportMap));
  // The bundled NimBLE wrapper registers only one characteristic per UUID.
  // Keyboard output and consumer reports would reuse the input report UUID.
  keyInput = hid->inputReport(1);
  keyInput->setCallbacks(&reportCallbacks);
  const uint8_t neutralKeys[8] = {};
  keyInput->setValue(neutralKeys, sizeof(neutralKeys));
  hid->startServices();

  BLEAdvertising *advertising = BLEDevice::getAdvertising();
  advertising->setAppearance(0x03C1);
  advertising->addServiceUUID(hid->hidService()->getUUID());
  advertising->setScanResponse(true);
  BLEDevice::startAdvertising();
  Serial.printf("BLE advertising as %s\n", name);
}

bool keyboard::ready() { return encrypted && subscribed; }

void keyboard::send(uint8_t usage) {
  if (!ready()) return;
  const uint8_t keys[8] = {0, 0, usage};
  keyInput->setValue(keys, sizeof(keys));
  keyInput->notify();
}
