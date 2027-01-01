#pragma once
#include <array>
#include <stddef.h>
#include <stdint.h>

namespace feedbackSettings {
constexpr size_t kPacketSize = 20;
constexpr uint8_t kEnabled = 1u << 0;
constexpr uint8_t kActivity = 1u << 1;
constexpr uint8_t kStartup = 1u << 2;
constexpr uint8_t kDiscovery = 1u << 3;
constexpr uint8_t kMode = 1u << 4;
constexpr uint8_t kCloseAfterApply = 1u << 5;

struct Config {
  uint8_t flags;
  uint16_t holdMs, discoverySeconds, idleSeconds;
  uint16_t startupMs, activityMs, discoveryPeriodMs, discoveryPulseMs, modePulseMs;
  uint8_t mouseCount, keyboardCount;
  bool enabled(uint8_t flag) const { return (flags & flag) != 0; }
};
using Packet = std::array<uint8_t, kPacketSize>;
void load();
Config get();
Packet encode();
bool save(const uint8_t *bytes, size_t size);
}
