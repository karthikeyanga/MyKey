#include "battery_sense.h"
#include "../stage1_input/config.h"
#include <Arduino.h>
#include <Preferences.h>
#include <esp_attr.h>
#include <atomic>

namespace {
constexpr uint32_t kPollIntervalMs = 25;
constexpr uint32_t kPressedThresholdMv = 800;
constexpr uint32_t kReleasedThresholdMv = 250;
constexpr uint8_t kReadingsPerPress = 5;
constexpr uint8_t kReleaseReadings = 2;
constexpr uint32_t kTopKohm = 56;
constexpr uint32_t kBottomKohm = 33;
constexpr uint32_t kMultiplierUnit = 10000;
constexpr uint16_t kDefaultMultiplier = (kMultiplierUnit * (kTopKohm + kBottomKohm) + kBottomKohm / 2) / kBottomKohm;
constexpr uint16_t kMinMultiplier = 15000;
constexpr uint16_t kMaxMultiplier = 40000;
constexpr char kNamespace[] = "mykey-battery";
constexpr char kMultiplierKey[] = "mult-v1";

RTC_DATA_ATTR uint32_t retainedCapture = 0;
std::atomic<uint32_t> capture{0}; // Sample ID in upper half, ADC millivolts in lower half.
std::atomic<uint16_t> multiplier{kDefaultMultiplier};
uint32_t lastPollAt = 0;
uint32_t sumMillivolts = 0;
uint8_t readings = 0;
uint8_t releasedReadings = 0;
bool armed = false;
}

void batterySense::begin() {
  Preferences store;
  if (store.begin(kNamespace, true)) {
    const uint16_t saved = store.getUShort(kMultiplierKey, kDefaultMultiplier);
    if (saved >= kMinMultiplier && saved <= kMaxMultiplier) multiplier = saved;
  }
  capture = retainedCapture;
}

bool batterySense::poll(uint32_t now) {
  if (now - lastPollAt < kPollIntervalMs) return false;
  lastPollAt = now;
  const uint32_t millivolts = analogReadMilliVolts(pins::kBatterySense);

  if (!armed) {
    if (millivolts >= kReleasedThresholdMv) releasedReadings = 0;
    else if (++releasedReadings == kReleaseReadings) armed = true;
    return false;
  }
  if (millivolts < kPressedThresholdMv) {
    sumMillivolts = 0;
    readings = 0;
    return false;
  }
  sumMillivolts += millivolts;
  if (++readings < kReadingsPerPress) return false;

  const uint16_t adcMillivolts = (sumMillivolts + kReadingsPerPress / 2) / kReadingsPerPress;
  const uint16_t sampleId = (retainedCapture >> 16) + 1;
  retainedCapture = (uint32_t(sampleId) << 16) | adcMillivolts;
  capture = retainedCapture;
  sumMillivolts = 0;
  readings = 0;
  releasedReadings = 0;
  armed = false;
  return true;
}

uint16_t batterySense::Reading::batteryMillivolts() const {
  return (uint32_t(adcMillivolts) * multiplier + kMultiplierUnit / 2) / kMultiplierUnit;
}

batterySense::Reading batterySense::lastReading() {
  const uint32_t current = capture.load();
  return {uint16_t(current), uint16_t(current >> 16), multiplier.load()};
}

uint16_t batterySense::lastMillivolts() { return lastReading().batteryMillivolts(); }

bool batterySense::calibrate(uint16_t sampleId, uint16_t referenceMillivolts) {
  const auto reading = lastReading();
  if (!reading.adcMillivolts || sampleId != reading.sampleId ||
      referenceMillivolts < 2500 || referenceMillivolts > 4400) return false;
  const uint32_t scale = (uint32_t(referenceMillivolts) * kMultiplierUnit + reading.adcMillivolts / 2) /
                         reading.adcMillivolts;
  if (scale < kMinMultiplier || scale > kMaxMultiplier) return false;
  if (scale == reading.multiplier) return true;

  Preferences store;
  if (!store.begin(kNamespace, false) || store.putUShort(kMultiplierKey, scale) != sizeof(uint16_t)) return false;
  multiplier = uint16_t(scale);
  return true;
}
