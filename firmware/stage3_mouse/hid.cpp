#include "hid.h"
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
}

bool hid::begin(const char *name) {
  if (!NimBLEDevice::init(name)) return false;
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);

  auto *server = NimBLEDevice::createServer();
  server->setCallbacks(&serverCallbacks, false);
  server->advertiseOnDisconnect(true);
  device.reset(new NimBLEHIDDevice(server));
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
  if (!server->start()) return false;

  auto *advertising = NimBLEDevice::getAdvertising();
  advertising->setAppearance(0x03C0); // Generic HID: keyboard and mouse.
  advertising->addServiceUUID(device->getHidService()->getUUID());
  advertising->enableScanResponse(true);
  advertising->setName(name);
  // BLE advertising interval units are 0.625 ms. Limit idle radio traffic
  // while disconnected without holding up the next connection for long.
  advertising->setMinInterval(160); // 100 ms.
  advertising->setMaxInterval(240); // 150 ms.
  if (!advertising->start()) return false;
  Serial.printf("BLE advertising as %s (keyboard and mouse)\n", name);
  return true;
}

bool hid::stop() {
  if (!NimBLEDevice::deinit(true)) return false;
  encrypted = false;
  subscriptions = 0;
  connection = kNoConnection;
  for (auto &input : inputs) input = nullptr;
  device.reset();
  return true;
}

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
