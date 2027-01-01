#pragma once
#include <array>
#include <stddef.h>
#include <stdint.h>

namespace keyboardProfiles {
constexpr size_t kMaxCustom = 4;
constexpr size_t kNameBytes = 25;
constexpr size_t kEntryBytes = 7 + kNameBytes;
constexpr size_t kPacketSize = 3 + (1 + kMaxCustom) * kEntryBytes;
using Packet = std::array<uint8_t, kPacketSize>;

struct Mapping {
  std::array<uint8_t, 5> keys; // Left, right, up, down, center click.
  bool repeat;
  uint8_t shortcut;
};

struct Entry {
  Mapping mapping;
  std::array<uint8_t, kNameBytes> name;
};

struct Config {
  uint8_t defaultShortcut;
  uint8_t count;
  std::array<Entry, 1 + kMaxCustom> entries; // Navigation followed by custom profiles.
  uint32_t revision;
};

bool validUsage(uint8_t key);
void load();
Config get();
Packet encode();
bool save(const uint8_t *bytes, size_t size);
}
