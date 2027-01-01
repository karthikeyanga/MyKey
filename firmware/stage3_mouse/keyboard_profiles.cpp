#include "keyboard_profiles.h"
#include <Preferences.h>
#include <algorithm>
#include <mutex>

namespace {
using namespace keyboardProfiles;
constexpr char kNamespace[] = "mykey-keys";
constexpr char kKey[] = "profiles-v1";
std::mutex lock;
std::mutex writeLock;
Config current{0x29, 0, {Entry{{{0x4a, 0x4d, 0x4b, 0x4e, 0x28}, false, 0x2b}, {}}}, 1};

bool decode(const uint8_t *bytes, size_t size, Config &out) {
  if (size != kPacketSize || bytes[0] != 1 || !validUsage(bytes[1]) || bytes[2] > kMaxCustom) return false;
  out.defaultShortcut = bytes[1];
  out.count = bytes[2];
  for (size_t i = 0; i < 1u + out.count; ++i) {
    const uint8_t *row = bytes + 3 + i * kEntryBytes;
    auto &entry = out.entries[i];
    if (row[5] > 1 || !std::all_of(row, row + 5, validUsage) || !validUsage(row[6])) return false;
    std::copy_n(row, 5, entry.mapping.keys.begin());
    entry.mapping.repeat = row[5];
    entry.mapping.shortcut = row[6];
    const uint8_t *name = row + 7;
    if (i && (!name[0] || !std::count(name, name + kNameBytes, uint8_t{0}))) return false;
    if (i) std::copy_n(name, kNameBytes, entry.name.begin());
  }
  return true;
}
}

bool keyboardProfiles::validUsage(uint8_t key) {
  return key == 0 || (key >= 4 && key <= 0x65) || key == 0xe9 || key == 0xea;
}

void keyboardProfiles::load() {
  Preferences store;
  Packet bytes{};
  Config loaded{};
  if (!store.begin(kNamespace, true) || store.getBytesLength(kKey) != bytes.size() ||
      store.getBytes(kKey, bytes.data(), bytes.size()) != bytes.size() ||
      !decode(bytes.data(), bytes.size(), loaded)) return;
  std::lock_guard<std::mutex> guard(lock);
  loaded.revision = current.revision;
  current = loaded;
}

keyboardProfiles::Config keyboardProfiles::get() {
  std::lock_guard<std::mutex> guard(lock);
  return current;
}

keyboardProfiles::Packet keyboardProfiles::encode() {
  const auto config = get();
  Packet bytes{};
  bytes[0] = 1;
  bytes[1] = config.defaultShortcut;
  bytes[2] = config.count;
  for (size_t i = 0; i < 1u + config.count; ++i) {
    const auto &entry = config.entries[i];
    uint8_t *row = bytes.data() + 3 + i * kEntryBytes;
    std::copy(entry.mapping.keys.begin(), entry.mapping.keys.end(), row);
    row[5] = entry.mapping.repeat;
    row[6] = entry.mapping.shortcut;
    std::copy(entry.name.begin(), entry.name.end(), row + 7);
  }
  return bytes;
}

bool keyboardProfiles::save(const uint8_t *bytes, size_t size) {
  Config next{};
  if (!decode(bytes, size, next)) return false;
  std::lock_guard<std::mutex> writer(writeLock);
  const auto previous = encode();
  if (std::equal(previous.begin(), previous.end(), bytes)) return true;
  Preferences store;
  if (!store.begin(kNamespace, false) || store.putBytes(kKey, bytes, size) != size) return false;
  std::lock_guard<std::mutex> guard(lock);
  next.revision = current.revision + 1;
  current = next;
  return true;
}
