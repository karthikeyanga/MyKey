#include "battery_sense.h"
#include "../stage1_input/config.h"
#include <Arduino.h>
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

RTC_DATA_ATTR uint16_t retainedMillivolts = 0;
std::atomic<uint16_t> lastReading{0};
uint32_t lastPollAt = 0;
uint32_t sumMillivolts = 0;
uint8_t readings = 0;
uint8_t releasedReadings = 0;
bool armed = false;
}

void batterySense::begin() {
  analogSetPinAttenuation(pins::kBatterySense, ADC_11db);
  lastReading = retainedMillivolts;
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

  constexpr uint32_t kDivisor = kBottomKohm * kReadingsPerPress;
  retainedMillivolts = (sumMillivolts * (kTopKohm + kBottomKohm) + kDivisor / 2) / kDivisor;
  lastReading = retainedMillivolts;
  sumMillivolts = 0;
  readings = 0;
  releasedReadings = 0;
  armed = false;
  return true;
}

uint16_t batterySense::lastMillivolts() { return lastReading.load(); }
