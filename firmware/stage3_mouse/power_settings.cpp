#include "power_settings.h"
#include <Preferences.h>

namespace {
constexpr char kNamespace[] = "mykey-power";
constexpr char kIdleKey[] = "idle-seconds";
uint32_t idleSeconds = powerSettings::kDefaultIdleSeconds;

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
  if (seconds == idleSeconds) return true;
  Preferences store;
  if (!store.begin(kNamespace, false) || store.putUInt(kIdleKey, seconds) != sizeof(seconds)) {
    return false;
  }
  idleSeconds = seconds;
  return true;
}
