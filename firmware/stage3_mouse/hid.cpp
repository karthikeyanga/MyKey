#include "hid.h"
#include "battery_sense.h"
#include "settings_service.h"
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <atomic>
#include <memory>

namespace {
uint8_t reportMap[] = {
    // Keyboard: modifiers, reserved byte, six key usages.
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x75, 0x08, 0x95, 0x01, 0x81, 0x01,
    0x19, 0x00, 0x29, 0x65, 0x15, 0x00, 0x25, 0x65,
    0x75, 0x08, 0x95, 0x06, 0x81, 0x00, 0xC0,
    // Mouse: two button bits, padding, and signed relative X/Y.
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x02,
    0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x02, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x75, 0x06, 0x95, 0x01, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F,
    0x75, 0x08, 0x95, 0x02, 0x81, 0x06, 0xC0, 0xC0,
    // Consumer control: volume increment and decrement.
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03,
    0x09, 0xE9, 0x09, 0xEA, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x75, 0x06, 0x95, 0x01, 0x81, 0x01, 0xC0,
};

constexpr uint16_t kNoConnection = 0xFFFF;
constexpr uint8_t reportId(hid::Report report) { return static_cast<uint8_t>(report); }

NimBLECharacteristic *inputs[4] = {};
std::unique_ptr<NimBLEHIDDevice> device;
std::atomic<uint16_t> connection{kNoConnection};
std::atomic<bool> encrypted{false};
std::atomic<uint8_t> subscriptions{0};
std::atomic<bool> batteryNotifyPending{false};
uint16_t publishedBatteryMillivolts = 0;
int publishedBatteryLevel = -1;
bool discoveryEnabled = false;
bool advertisedWhileConnected = false;
bool advertisedWithSettings = false;
uint32_t discoveryAttemptAt = 0;
uint32_t discoveryStartedAt = 0;
uint32_t discoveryDurationMs = 0;
std::atomic<bool> discoveryCloseRequested{false};

bool acceptPeer(uint16_t handle) {
  uint16_t expected = kNoConnection;
  return connection.compare_exchange_strong(expected, handle) || expected == handle;
}

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *server, NimBLEConnInfo &peer) override {
    if (!acceptPeer(peer.getConnHandle())) {
      server->disconnect(peer.getConnHandle());
      return;
    }
    // A bonded host can restore its subscriptions before this callback.
    // Keep those bits until disconnect.
    encrypted = peer.isEncrypted();
    Serial.printf("BLE connected handle=%u\n", peer.getConnHandle());
    if (!encrypted) NimBLEDevice::startSecurity(peer.getConnHandle());
  }

  void onDisconnect(NimBLEServer *, NimBLEConnInfo &peer, int reason) override {
    if (connection == peer.getConnHandle()) {
      encrypted = false;
      subscriptions = 0;
      batteryNotifyPending = false;
      connection = kNoConnection;
    }
    Serial.printf("BLE disconnected reason=0x%04x\n", reason);
  }

  void onAuthenticationComplete(NimBLEConnInfo &peer) override {
    if (acceptPeer(peer.getConnHandle())) encrypted = peer.isEncrypted();
    Serial.printf("BLE security encrypted=%d bonded=%d\n", peer.isEncrypted(), peer.isBonded());
  }
};

class ReportCallbacks : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic *characteristic, NimBLEConnInfo &peer,
                   uint16_t value) override {
    if (!acceptPeer(peer.getConnHandle())) return;
    if (characteristic == device->getBatteryLevel()) {
      batteryNotifyPending = (value & 1u) != 0;
      return;
    }
    for (uint8_t id = 1; id < 4; ++id) {
      if (characteristic != inputs[id]) continue;
      const uint8_t bit = 1u << id;
      if (value & 1u) subscriptions.fetch_or(bit);
      else subscriptions.fetch_and(static_cast<uint8_t>(~bit));
      Serial.printf("BLE report %u subscribed=%d\n", id, (value & 1u) != 0);
      break;
    }
  }
};

ServerCallbacks serverCallbacks;
ReportCallbacks reportCallbacks;

bool send(hid::Report report, const uint8_t *data, size_t size) {
  const uint16_t peer = connection;
  return peer != kNoConnection && hid::ready(report) &&
         inputs[reportId(report)]->notify(data, size, peer);
}

bool startDiscovery(bool connected, bool settingsOpen) {
  auto *advertising = NimBLEDevice::getAdvertising();
  if (settingsOpen != advertisedWithSettings) {
    const bool changed = settingsOpen ? advertising->addServiceUUID(settingsService::kUuid)
                                      : advertising->removeServiceUUID(settingsService::kUuid);
    if (!changed) return false;
    advertisedWithSettings = settingsOpen;
  }
  // Units are 0.625 ms. Keep discovery available on the current HID host,
  // but use fewer radio events once that host has connected.
  advertising->setMinInterval(connected ? 1280 : 160);
  advertising->setMaxInterval(connected ? 1600 : 240);
  if (!advertising->start()) return false;
  advertisedWhileConnected = connected;
  Serial.printf("BLE discovery active (%s)\n", connected ? "HID host connected" : "waiting for host");
  return true;
}
}

bool hid::begin(const char *name) {
  if (!NimBLEDevice::init(name)) return false;
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);

  auto *server = NimBLEDevice::createServer();
  server->setCallbacks(&serverCallbacks, false);
  server->advertiseOnDisconnect(false);
  device.reset(new NimBLEHIDDevice(server));
  publishedBatteryMillivolts = 0;
  publishedBatteryLevel = -1;
  batteryNotifyPending = false;
  device->getBatteryLevel()->setCallbacks(&reportCallbacks);
  device->setManufacturer(name);
  device->setHidInfo(0, 0x02);
  device->setReportMap(reportMap, sizeof(reportMap));

  for (uint8_t id = 1; id < 4; ++id) {
    inputs[id] = device->getInputReport(id);
    if (!inputs[id]) return false;
    inputs[id]->setCallbacks(&reportCallbacks);
  }
  const uint8_t neutral[8] = {};
  inputs[1]->setValue(neutral, 8);
  inputs[2]->setValue(neutral, 3);
  inputs[3]->setValue(neutral, 1);
  if (!settingsService::add(server)) return false;
  if (!server->start()) return false;
  refreshBatteryLevel();
  settingsService::announceChanges();

  auto *advertising = NimBLEDevice::getAdvertising();
  advertising->setAppearance(0x03C0); // Generic HID: keyboard and mouse.
  if (!advertising->addServiceUUID(device->getHidService()->getUUID())) return false;
  advertisedWithSettings = false;
  advertising->enableScanResponse(true);
  NimBLEAdvertisementData response;
  if (!response.setName(name) || !advertising->setScanResponseData(response)) return false;
  discoveryDurationMs = 0;
  discoveryCloseRequested = false;
  discoveryAttemptAt = millis();
  discoveryEnabled = startDiscovery(false, false);
  if (!discoveryEnabled) return false;
  Serial.printf("BLE advertising as %s (keyboard and mouse)\n", name);
  return true;
}

bool hid::stop() {
  discoveryEnabled = false;
  if (!NimBLEDevice::deinit(true)) return false;
  encrypted = false;
  subscriptions = 0;
  connection = kNoConnection;
  for (auto &input : inputs) input = nullptr;
  device.reset();
  return true;
}

void hid::refreshBatteryLevel() {
  if (!device) return;
  const uint16_t millivolts = batterySense::lastMillivolts();
  if (!millivolts) return;
  const bool connected = encrypted.load();
  const bool newSubscriber = connected && batteryNotifyPending.exchange(false);
  if (millivolts == publishedBatteryMillivolts && !newSubscriber) return;

  const uint8_t level = batterySense::estimatePercent(millivolts);
  publishedBatteryMillivolts = millivolts;
  if (level != publishedBatteryLevel || newSubscriber) device->setBatteryLevel(level, connected);
  publishedBatteryLevel = level;
}

void hid::maintainDiscovery(uint32_t now) {
  const bool closeRequested = discoveryCloseRequested.exchange(false);
  if (discoveryDurationMs && (closeRequested || now - discoveryStartedAt >= discoveryDurationMs)) {
    discoveryDurationMs = 0;
    discoveryAttemptAt = now - 500;
  }
  if (!discoveryEnabled || now - discoveryAttemptAt < 500) return;
  discoveryAttemptAt = now;
  const bool connected = connection.load() != kNoConnection;
  const bool settingsOpen = discoveryDurationMs != 0;
  auto *advertising = NimBLEDevice::getAdvertising();
  if (connected && !settingsOpen) {
    if (advertising->isAdvertising() && advertising->stop()) Serial.println("BLE companion discovery closed; HID stays connected");
    return;
  }
  if (advertising->isAdvertising()) {
    if ((connected == advertisedWhileConnected && settingsOpen == advertisedWithSettings) ||
        !advertising->stop()) return;
  }
  startDiscovery(connected, settingsOpen);
}

void hid::openDiscovery(uint32_t now, uint16_t seconds) {
  discoveryStartedAt = now;
  discoveryDurationMs = uint32_t(seconds) * 1000;
  discoveryAttemptAt = now - 500;
  Serial.printf("BLE companion discovery open for %u s\n", seconds);
}

void hid::closeDiscovery() { discoveryCloseRequested = true; }

bool hid::isDiscovering() { return discoveryEnabled && NimBLEDevice::getAdvertising()->isAdvertising(); }

bool hid::ready(Report report) {
  return encrypted && (subscriptions.load() & (1u << reportId(report)));
}

bool hid::keys(uint8_t arrow, uint8_t action) {
  const uint8_t value[8] = {0, 0, arrow, action};
  return send(Report::Keyboard, value, sizeof(value));
}

bool hid::mouse(uint8_t buttons, int8_t x, int8_t y) {
  const uint8_t value[] = {buttons, static_cast<uint8_t>(x), static_cast<uint8_t>(y)};
  return send(Report::Mouse, value, sizeof(value));
}

bool hid::consumer(uint8_t bits) { return send(Report::Consumer, &bits, 1); }
