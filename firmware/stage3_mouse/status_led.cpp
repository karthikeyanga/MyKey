#include "status_led.h"
#include <driver/gpio.h>

namespace {
constexpr gpio_num_t kPin = GPIO_NUM_8;
struct Event {
  bool pending = false;
  uint32_t startedAt = 0;
  void start(uint32_t now) { startedAt = now; pending = true; }
  bool active(uint32_t now, uint32_t duration) {
    if (pending && now - startedAt >= duration) pending = false;
    return pending;
  }
};
Event startup, activityEvent, modeEvent;
bool mouseMode = true;
bool lit = false;
bool wasDiscovering = false;
uint32_t discoverySince = 0;

void show(bool on) {
  if (on != lit) {
    gpio_set_level(kPin, on ? 0 : 1);
    lit = on;
  }
}
}

void statusLed::begin(uint32_t now, bool coldBoot) {
  gpio_set_level(kPin, 1);
  gpio_set_direction(kPin, GPIO_MODE_OUTPUT);
  if (coldBoot) startup.start(now);
}

void statusLed::activity(uint32_t now) { activityEvent.start(now); }

void statusLed::modeChanged(uint32_t now, bool mouse) {
  mouseMode = mouse;
  modeEvent.start(now);
}

void statusLed::update(uint32_t now, bool discovering, const feedbackSettings::Config &c) {
  using namespace feedbackSettings;
  const uint32_t modeSlot = c.modePulseMs * 2u;
  const uint32_t modeDuration = modeSlot * (mouseMode ? c.mouseCount : c.keyboardCount);
  const bool start = startup.active(now, c.startupMs) && c.enabled(kStartup);
  const bool mode = modeEvent.active(now, modeDuration) && c.enabled(kMode);
  const bool activity = activityEvent.active(now, c.activityMs) && c.enabled(kActivity);
  if (discovering && !wasDiscovering) discoverySince = now;
  wasDiscovering = discovering;

  bool on = start;
  if (!start && mode) on = (now - modeEvent.startedAt) % modeSlot < c.modePulseMs;
  else if (!start && activity) on = true;
  else if (!start && discovering && c.enabled(kDiscovery))
    on = (now - discoverySince) % c.discoveryPeriodMs < c.discoveryPulseMs;
  show(c.enabled(kEnabled) && on);
}

void statusLed::off() { show(false); }
