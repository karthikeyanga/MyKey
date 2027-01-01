#include "settings_service.h"
#include "battery_sense.h"
#include "control_settings.h"
#include "feedback_settings.h"
#include "hid.h"
#include "keyboard_profiles.h"
#include "power_settings.h"
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <services/gatt/ble_svc_gatt.h>
#include <atomic>

namespace {
constexpr char kConfig[] = "7fdc0002-9c13-49cf-8e97-a58d6434abfe";
constexpr char kSample[] = "7fdc0003-9c13-49cf-8e97-a58d6434abfe";
constexpr char kIdle[]   = "7fdc0004-9c13-49cf-8e97-a58d6434abfe";
constexpr char kFeedback[] = "7fdc0005-9c13-49cf-8e97-a58d6434abfe";
constexpr char kSession[] = "7fdc0006-9c13-49cf-8e97-a58d6434abfe";
constexpr char kProfiles[] = "7fdc0007-9c13-49cf-8e97-a58d6434abfe";
constexpr char kBattery[] = "7fdc0008-9c13-49cf-8e97-a58d6434abfe";
constexpr char kBatteryCalibration[] = "7fdc0009-9c13-49cf-8e97-a58d6434abfe";
constexpr char kOrientation[] = "7fdc000a-9c13-49cf-8e97-a58d6434abfe";
std::atomic<uint32_t> axes{2156 | (2120u << 16)};
NimBLEService *settingsGatt = nullptr;
NimBLECharacteristic *lastSettingsGatt = nullptr;

enum class Kind { Config, Sample, Idle, Feedback, Session, Profiles, Battery, BatteryCalibration, Orientation };
class SettingsCallbacks : public NimBLECharacteristicCallbacks {
 public:
  explicit SettingsCallbacks(Kind kind) : kind_(kind) {}
  void onRead(NimBLECharacteristic *ch, NimBLEConnInfo &) override { refresh(ch); }
  void onWrite(NimBLECharacteristic *ch, NimBLEConnInfo &peer) override {
    if (peer.isEncrypted() && peer.isBonded()) {
      const auto value = ch->getValue();
      if (kind_ == Kind::Config) {
        controlSettings::save(value.data(), value.size());
      } else if (kind_ == Kind::Feedback) {
        feedbackSettings::save(value.data(), value.size());
      } else if (kind_ == Kind::Profiles) {
        keyboardProfiles::save(value.data(), value.size());
      } else if (kind_ == Kind::Orientation && value.size() == 2) {
        const auto *bytes = value.data();
        controlSettings::saveOrientation(bytes[0] | (uint16_t(bytes[1]) << 8));
      } else if (kind_ == Kind::BatteryCalibration && value.size() == 4) {
        const auto *bytes = value.data();
        batterySense::calibrate(bytes[0] | (uint16_t(bytes[1]) << 8),
                                bytes[2] | (uint16_t(bytes[3]) << 8));
      } else if (kind_ == Kind::Session && value.size() == 1 && value.data()[0] == 1) {
        hid::closeDiscovery();
      } else if (kind_ == Kind::Idle && value.size() == 4) {
        const auto *b = value.data();
        powerSettings::setIdleTimeoutSeconds(uint32_t(b[0]) | (uint32_t(b[1]) << 8) |
                                             (uint32_t(b[2]) << 16) | (uint32_t(b[3]) << 24));
      }
    }
    // A read after write confirms the value that actually persisted.
    refresh(ch);
  }
 private:
  void refresh(NimBLECharacteristic *ch) {
    if (kind_ == Kind::Session) return;
    if (kind_ == Kind::Orientation) {
      const uint16_t degrees = controlSettings::get().orientationDegrees;
      const uint8_t bytes[] = {uint8_t(degrees), uint8_t(degrees >> 8)};
      ch->setValue(bytes, sizeof(bytes));
      return;
    }
    if (kind_ == Kind::Battery) {
      const uint16_t millivolts = batterySense::lastMillivolts();
      const uint8_t bytes[] = {uint8_t(millivolts), uint8_t(millivolts >> 8)};
      ch->setValue(bytes, sizeof(bytes));
      return;
    }
    if (kind_ == Kind::BatteryCalibration) {
      const auto reading = batterySense::lastReading();
      const uint16_t fields[] = {reading.adcMillivolts, reading.sampleId, reading.multiplier, reading.batteryMillivolts()};
      uint8_t bytes[8];
      for (size_t i = 0; i < 4; ++i) {
        bytes[i * 2] = fields[i] & 0xff;
        bytes[i * 2 + 1] = fields[i] >> 8;
      }
      ch->setValue(bytes, sizeof(bytes));
      return;
    }
    if (kind_ == Kind::Profiles) {
      const auto bytes = keyboardProfiles::encode();
      ch->setValue(bytes.data(), bytes.size());
      return;
    }
    if (kind_ == Kind::Feedback) {
      const auto bytes = feedbackSettings::encode();
      ch->setValue(bytes.data(), bytes.size());
      return;
    }
    if (kind_ == Kind::Config) {
      const auto bytes = controlSettings::encode();
      ch->setValue(bytes.data(), bytes.size());
      return;
    }
    const uint32_t value = kind_ == Kind::Idle ? powerSettings::idleTimeoutSeconds() : axes.load();
    const uint8_t bytes[] = {uint8_t(value), uint8_t(value >> 8), uint8_t(value >> 16), uint8_t(value >> 24)};
    ch->setValue(bytes, sizeof(bytes));
  }
  Kind kind_;
};

SettingsCallbacks configCallbacks(Kind::Config), sampleCallbacks(Kind::Sample), idleCallbacks(Kind::Idle);
SettingsCallbacks feedbackCallbacks(Kind::Feedback), sessionCallbacks(Kind::Session);
SettingsCallbacks profilesCallbacks(Kind::Profiles);
SettingsCallbacks batteryCallbacks(Kind::Battery);
SettingsCallbacks batteryCalibrationCallbacks(Kind::BatteryCalibration);
SettingsCallbacks orientationCallbacks(Kind::Orientation);
}

bool settingsService::add(NimBLEServer *server) {
  auto *service = server->createService(kUuid);
  if (!service) return false;
  constexpr auto read = NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_ENC;
  constexpr auto write = NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_ENC;
  auto *config = service->createCharacteristic(kConfig, read | write, controlSettings::kPacketSize);
  auto *samples = service->createCharacteristic(kSample, read, 4);
  auto *idle = service->createCharacteristic(kIdle, read | write, 4);
  auto *feedback = service->createCharacteristic(kFeedback, read | write, feedbackSettings::kPacketSize);
  auto *session = service->createCharacteristic(kSession, write, 1);
  auto *profiles = service->createCharacteristic(kProfiles, read | write, keyboardProfiles::kPacketSize);
  auto *battery = service->createCharacteristic(kBattery, read, 2);
  auto *calibration = service->createCharacteristic(kBatteryCalibration, read | write, 8);
  auto *orientation = service->createCharacteristic(kOrientation, read | write, 2);
  if (!config || !samples || !idle || !feedback || !session || !profiles || !battery || !calibration || !orientation) return false;
  config->setCallbacks(&configCallbacks);
  samples->setCallbacks(&sampleCallbacks);
  idle->setCallbacks(&idleCallbacks);
  feedback->setCallbacks(&feedbackCallbacks);
  session->setCallbacks(&sessionCallbacks);
  profiles->setCallbacks(&profilesCallbacks);
  battery->setCallbacks(&batteryCallbacks);
  calibration->setCallbacks(&batteryCalibrationCallbacks);
  orientation->setCallbacks(&orientationCallbacks);
  settingsGatt = service;
  lastSettingsGatt = orientation;
  return true;
}

void settingsService::announceChanges() {
  // Refresh bonded hosts' cached settings handles without invalidating HID.
  ble_svc_gatt_changed(settingsGatt->getHandle(), lastSettingsGatt->getHandle());
}

void settingsService::sample(uint16_t x, uint16_t y) { axes = uint32_t(x) | (uint32_t(y) << 16); }
