#include "power_settings.h"
#include <Preferences.h>
#include <atomic>
#include <mutex>

namespace {
constexpr char kNamespace[] = "mykey-power";
constexpr char kIdleKey[] = "idle-seconds";
std::atomic<uint32_t> idleSeconds{powerSettings::kDefaultIdleSeconds};
std::mutex writeLock;

bool valid(uint32_t seconds) {
  return seconds == 0 || (seconds >= powerSettings::kMinIdleSeconds &&
                          seconds <= powerSettings::kMaxIdleSeconds);
}
}

void powerSettings::load() {
  Preferences store;
  if (!store.begin(kNamespace, true)) return;
  const uint32_t saved = store.getUInt(kIdleKey, kDefaultIdleSeconds);
  idleSeconds = valid(saved) ? saved : kDefaultIdleSeconds;
}

uint32_t powerSettings::idleTimeoutSeconds() { return idleSeconds; }

bool powerSettings::setIdleTimeoutSeconds(uint32_t seconds) {
  if (!valid(seconds)) return false;
  std::lock_guard<std::mutex> guard(writeLock);
  if (seconds == idleSeconds) return true;
  Preferences store;
  if (!store.begin(kNamespace, false) || store.putUInt(kIdleKey, seconds) != sizeof(seconds)) {
    return false;
  }
  idleSeconds = seconds;
  return true;
}
