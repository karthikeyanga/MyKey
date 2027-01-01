#pragma once
#include <array>
#include <stddef.h>
#include <stdint.h>

namespace controlSettings {
constexpr size_t kPacketSize = 20;
using Packet = std::array<uint8_t, kPacketSize>;
struct Axis {
  uint16_t minimum, center, maximum;
};
struct Config {
  Axis x, y;
  uint8_t deadZonePercent;
  uint8_t pointerSpeed;
  bool repeat;
  std::array<uint8_t, 5> keys; // Left, right, up, down, center click.
  uint16_t orientationDegrees;
  uint32_t revision;
};
void load();
Config get();
Packet encode();
bool save(const uint8_t *bytes, size_t size);
bool saveOrientation(uint16_t degrees);
}
