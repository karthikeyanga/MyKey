#include "feedback_settings.h"
#include <Preferences.h>
#include <mutex>

namespace {
using namespace feedbackSettings;
constexpr char kNamespace[] = "mykey-feedback";
constexpr char kKey[] = "config-v1";
constexpr uint8_t kAllFlags = kEnabled | kActivity | kStartup | kDiscovery | kMode | kCloseAfterApply;
std::mutex readLock;
std::mutex writeLock;
Config current{kAllFlags, 5000, 60, 300, 2000, 55, 2000, 60, 90, 2, 3};

uint16_t read16(const uint8_t *b) { return b[0] | (uint16_t(b[1]) << 8); }
bool inRange(uint16_t n, uint16_t lower, uint16_t upper) { return n >= lower && n <= upper; }

bool decode(const uint8_t *b, size_t size, Config &c) {
  if (size != kPacketSize || b[0] != 1 || (b[1] & ~kAllFlags)) return false;
  c = {b[1], read16(b+2), read16(b+4), read16(b+6), read16(b+8), read16(b+10),
       read16(b+12), read16(b+14), read16(b+16), b[18], b[19]};
  return inRange(c.holdMs, 2000, 12000) && inRange(c.discoverySeconds, 15, 180) &&
         inRange(c.idleSeconds, 30, 1800) && c.startupMs <= 5000 &&
         inRange(c.activityMs, 20, 250) && inRange(c.discoveryPeriodMs, 500, 5000) &&
         inRange(c.discoveryPulseMs, 25, 250) && inRange(c.modePulseMs, 40, 250) &&
         inRange(c.mouseCount, 1, 8) && inRange(c.keyboardCount, 1, 8);
}
}

void feedbackSettings::load() {
  Preferences store;
  Packet bytes{};
  if (!store.begin(kNamespace, true) || store.getBytesLength(kKey) != bytes.size() ||
      store.getBytes(kKey, bytes.data(), bytes.size()) != bytes.size()) return;
  Config loaded{};
  if (decode(bytes.data(), bytes.size(), loaded)) {
    std::lock_guard<std::mutex> guard(readLock);
    current = loaded;
  }
}

feedbackSettings::Config feedbackSettings::get() {
  std::lock_guard<std::mutex> guard(readLock);
  return current;
}

feedbackSettings::Packet feedbackSettings::encode() {
  const Config c = get();
  const uint16_t options[] = {c.holdMs, c.discoverySeconds, c.idleSeconds, c.startupMs,
                             c.activityMs, c.discoveryPeriodMs, c.discoveryPulseMs, c.modePulseMs};
  Packet bytes{1, c.flags};
  for (size_t i = 0; i < 8; ++i) {
    bytes[2+i*2] = options[i] & 0xff;
    bytes[3+i*2] = options[i] >> 8;
  }
  bytes[18] = c.mouseCount;
  bytes[19] = c.keyboardCount;
  return bytes;
}

bool feedbackSettings::save(const uint8_t *bytes, size_t size) {
  Config next{};
  if (!decode(bytes, size, next)) return false;
  std::lock_guard<std::mutex> writer(writeLock);
  Preferences store;
  if (!store.begin(kNamespace, false) || store.putBytes(kKey, bytes, size) != size) return false;
  std::lock_guard<std::mutex> guard(readLock);
  current = next;
  return true;
}
