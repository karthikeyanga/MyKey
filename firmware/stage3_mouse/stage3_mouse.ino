#include <Arduino.h>
#include <esp_attr.h>
#include <esp_sleep.h>
#include "../stage1_input/config.h"
#include "battery_sense.h"
#include "connected_power.h"
#include "control_settings.h"
#include "settings_service.h"
#include "hid.h"
#include "feedback_settings.h"
#include "keyboard_profiles.h"
#include "status_led.h"
#include "stick_rotation.h"
#include "power_settings.h"
#include "sleep_check.h"

namespace {
constexpr char kName[] = "MyKey";
constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kMouseIntervalMs = 16;
constexpr uint32_t kKeyTapMs = 45;
constexpr uint32_t kProfileHoldMs = 2000;
constexpr uint32_t kCenterSettleMs = 50;
constexpr uint32_t kFastPollMs = 5;
constexpr uint32_t kIdlePollMs = 20;
constexpr uint32_t kSlowPollAfterMs = 3000;
constexpr uint32_t kFirstRepeatMs = 450;
constexpr uint32_t kShallowRepeatMs = 280;
constexpr uint32_t kDeepRepeatMs = 100;
constexpr int kFullDeflection = 2048;
enum Direction : uint8_t { Left, Right, Up, Down, NoDirection };
controlSettings::Config controls;
StickRotation stickRotation;
keyboardProfiles::Config profiles;
uint8_t profileIndex = 0;
int deadZone;
int releaseZone;
Direction repeatDirection = NoDirection;

struct Button {
  uint8_t pin;
  bool down = false;
  bool candidate = false;
  uint32_t changedAt = 0;

  bool update(uint32_t now) {
    const bool raw = digitalRead(pin) == LOW;
    if (raw != candidate) {
      candidate = raw;
      changedAt = now;
      if (pin == pins::kJoystickSwitch) {
        Serial.printf("[%lu] GPIO6 raw=%s (%s)\n", now, raw ? "LOW" : "HIGH",
                      raw ? "pressed" : "released");
      }
    }
    if (down == candidate || now - changedAt < kDebounceMs) return false;
    down = candidate;
    if (pin == pins::kJoystickSwitch) {
      Serial.printf("[%lu] GPIO6 debounced=%s\n", now, down ? "pressed" : "released");
    }
    return down;
  }
};

Button click{pins::kJoystickSwitch};
Button mode{pins::kButton1};
Button secondary{pins::kButton2};
bool profilePressTracked = false;
bool profileWasHeld = false;
uint32_t profilePressedAt = 0;
uint8_t pendingShortcut = 0;

bool mouseMode = true;
bool modePressTracked = false;
bool modeWasHeld = false;
uint32_t modePressedAt = 0;
uint16_t modeHoldMs = 5000;
bool activityDeflected = false;
RTC_DATA_ATTR bool resumeIdleMode = false;
RTC_DATA_ATTR bool savedMouseMode = true;
uint32_t lastActivityAt = 0;
uint32_t idleTimeoutSeconds = 0;
bool armed = false;
bool needsNeutral = false;
bool stickLatched = false;
bool settlingAtCenter = false;
uint32_t centerSince = 0;
uint8_t sentArrow = 0;
uint8_t pendingArrow = 0;
uint8_t repeatArrow = 0;
bool repeatStarted = false;
bool pendingArrowIsRepeat = false;
uint32_t repeatSince = 0;
uint8_t sentAction = 0;
uint8_t pendingAction = 0;
uint8_t sentConsumer = 0;
uint8_t pendingConsumer = 0;
uint32_t actionPressedAt = 0;
uint32_t arrowPressedAt = 0;
uint32_t consumerPressedAt = 0;
uint32_t lastMouseAt = 0;
uint8_t previousMouseButtons = 0;
bool tracingMouseRelease = false;
bool loggedMouseMotion = false;
bool loggedMouseFailure = false;
uint32_t mouseReleasedAt = 0;

bool neutralize() {
  const bool keysReleased = !hid::ready(hid::Report::Keyboard) || hid::keys(0, 0);
  const bool consumerReleased = !hid::ready(hid::Report::Consumer) || hid::consumer(0);
  const bool mouseReleased = !hid::ready(hid::Report::Mouse) || hid::mouse(0, 0, 0);
  if (!(keysReleased && consumerReleased && mouseReleased)) return false;
  sentArrow = pendingArrow = repeatArrow = sentAction = pendingAction = sentConsumer = pendingConsumer = 0;
  pendingShortcut = 0;
  repeatStarted = pendingArrowIsRepeat = false;
  repeatDirection = NoDirection;
  stickLatched = settlingAtCenter = false;
  previousMouseButtons = 0;
  tracingMouseRelease = false;
  return true;
}

int8_t mouseStep(int offset) {
  const int distance = abs(offset) - deadZone;
  if (distance <= 0) return 0;
  const int step = 1 + (controls.pointerSpeed - 1) * distance / (kFullDeflection - deadZone);
  return static_cast<int8_t>(offset < 0 ? -step : step);
}

void updateMouse(int x, int y, uint32_t now) {
  const uint8_t buttons = (click.down ? 1 : 0) | (secondary.down ? 2 : 0);
  if (now - lastMouseAt < kMouseIntervalMs) return;
  if (tracingMouseRelease && now - mouseReleasedAt >= 4000) {
    if (!loggedMouseMotion) Serial.println("Mouse: no motion report sent in 4 s after release");
    tracingMouseRelease = false;
  }
  if (buttons != previousMouseButtons) {
    lastMouseAt = now;
    // Deliver button transitions on their own so movement cannot delay a release.
    if (!hid::mouse(buttons, 0, 0)) {
      if (!loggedMouseFailure) Serial.printf("[%lu] HID mouse button send failed\n", now);
      loggedMouseFailure = true;
      return;
    }
    if ((previousMouseButtons & 1) && !(buttons & 1)) {
      mouseReleasedAt = now;
      tracingMouseRelease = true;
      loggedMouseMotion = false;
    }
    loggedMouseFailure = false;
    previousMouseButtons = buttons;
    Serial.printf("[%lu] HID mouse buttons=0x%02x\n", now, buttons);
    return;
  }
  const int8_t dx = mouseStep(x);
  const int8_t dy = mouseStep(y);
  if (dx == 0 && dy == 0) return;
  lastMouseAt = now;
  const bool sent = hid::mouse(buttons, dx, dy);
  if (tracingMouseRelease && !loggedMouseMotion && (sent || !loggedMouseFailure)) {
    Serial.printf("[%lu] HID mouse motion %s +%lu ms after release (dx=%d dy=%d)\n",
                  now, sent ? "sent" : "send failed", now - mouseReleasedAt, dx, dy);
    loggedMouseMotion = sent;
    loggedMouseFailure = !sent;
  }
}

int scaledAxis(int offset, int negativeTravel, int positiveTravel) {
  const int travel = offset < 0 ? negativeTravel : positiveTravel;
  return constrain(offset * kFullDeflection / max(travel, 1), -kFullDeflection, kFullDeflection);
}

uint8_t tapUsage(uint8_t sent, uint8_t pending, uint32_t elapsed) {
  if (!sent) return pending;
  return elapsed < kKeyTapMs ? sent : 0;
}

void updateArrowRepeat(int x, int y, uint32_t now) {
  if (!repeatArrow || repeatDirection == NoDirection) return;
  const bool horizontal = repeatDirection == Left || repeatDirection == Right;
  const int along = repeatDirection == Left ? -x : repeatDirection == Right ? x : repeatDirection == Up ? -y : y;
  const int across = horizontal ? abs(y) : abs(x);
  if (along <= deadZone || across > along + releaseZone) {
    // A weak deflection or a different direction stops the repeat timer.
    repeatStarted = false;
    repeatSince = now;
    if (pendingArrowIsRepeat) {
      pendingArrow = 0;
      pendingArrowIsRepeat = false;
    }
    return;
  }

  const int travel = along - deadZone;
  const int range = kFullDeflection - deadZone;
  const uint32_t repeatMs = kShallowRepeatMs - (kShallowRepeatMs - kDeepRepeatMs) * travel / range;
  const uint32_t interval = repeatStarted ? repeatMs : kFirstRepeatMs;
  if (!sentArrow && !pendingArrow && now - repeatSince >= interval) {
    pendingArrow = repeatArrow;
    pendingArrowIsRepeat = true;
  }
}

void updateStickGesture(int x, int y, uint32_t now, const keyboardProfiles::Mapping &mapping) {
  const int travel = max(abs(x), abs(y));
  if (stickLatched) {
    updateArrowRepeat(x, y, now);
    if (travel > releaseZone) {
      settlingAtCenter = false;
    } else if (!settlingAtCenter) {
      settlingAtCenter = true;
      centerSince = now;
    } else if (now - centerSince >= kCenterSettleMs) {
      stickLatched = settlingAtCenter = false;
      repeatArrow = 0;
      repeatDirection = NoDirection;
    }
    return;
  }
  if (travel <= deadZone) return;

  stickLatched = true;
  const bool horizontal = abs(x) >= abs(y);
  const Direction direction = horizontal ? (x < 0 ? Left : Right) : (y < 0 ? Up : Down);
  const uint8_t key = mapping.keys[direction];
  if (key == 0xe9 || key == 0xea) {
    pendingConsumer = key == 0xe9 ? 1 : 2;
    return;
  }
  if (!key) return;
  pendingArrow = key;
  repeatArrow = mapping.repeat ? key : 0;
  repeatDirection = mapping.repeat ? direction : NoDirection;
  repeatSince = now;
  repeatStarted = pendingArrowIsRepeat = false;
  Serial.printf("[%lu] Stick gesture x=%d y=%d arrow=0x%02x\n", now, x, y, pendingArrow);
}

void updateProfileButton(bool pressed, uint32_t now) {
  if (pressed) {
    profilePressTracked = true;
    profileWasHeld = false;
    profilePressedAt = secondary.changedAt;
  }
  if (!profilePressTracked) return;
  const bool released = !secondary.candidate && !secondary.down;
  if (!profileWasHeld && (secondary.candidate || released) &&
      (secondary.candidate ? now : secondary.changedAt) - profilePressedAt >= kProfileHoldMs) {
    profileWasHeld = true;
    profileIndex = (profileIndex + 1) % (2 + profiles.count);
    repeatArrow = 0;
    repeatDirection = NoDirection;
    if (pendingArrowIsRepeat) pendingArrow = 0;
    pendingArrowIsRepeat = false;
    Serial.printf("Keyboard profile %u of %u\n", profileIndex + 1, profiles.count + 2);
  }
  if (released) {
    profilePressTracked = false;
    if (!profileWasHeld) {
      pendingShortcut = profileIndex ? profiles.entries[profileIndex - 1].mapping.shortcut : profiles.defaultShortcut;
      Serial.printf("GPIO10 shortcut 0x%02x\n", pendingShortcut);
    }
  }
}

void updateKeyboard(int x, int y, bool clicked, uint32_t now) {
  const keyboardProfiles::Mapping mapping = profileIndex ? profiles.entries[profileIndex - 1].mapping :
      keyboardProfiles::Mapping{controls.keys, controls.repeat, profiles.defaultShortcut};
  updateStickGesture(x, y, now, mapping);
  if (clicked) {
    const uint8_t key = mapping.keys[4];
    if (key == 0xe9 || key == 0xea) pendingConsumer = key == 0xe9 ? 1 : 2;
    else if (key) pendingAction = key;
  }
  if (pendingShortcut == 0xe9 || pendingShortcut == 0xea) {
    if (!pendingConsumer) {
      pendingConsumer = pendingShortcut == 0xe9 ? 1 : 2;
      pendingShortcut = 0;
    }
  } else if (pendingShortcut && !pendingAction) {
    pendingAction = pendingShortcut;
    pendingShortcut = 0;
  }

  const uint8_t arrow = tapUsage(sentArrow, pendingArrow, now - arrowPressedAt);
  const uint8_t action = tapUsage(sentAction, pendingAction, now - actionPressedAt);
  if ((arrow != sentArrow || action != sentAction) && hid::keys(arrow, action)) {
    if (arrow != sentArrow) {
      if (sentArrow) Serial.printf("[%lu] HID arrow up 0x%02x\n", now, sentArrow);
      if (arrow) {
        pendingArrow = 0;
        arrowPressedAt = now;
        repeatSince = now;
        repeatStarted = pendingArrowIsRepeat;
        Serial.printf("[%lu] HID arrow down 0x%02x%s\n", now, arrow,
                      pendingArrowIsRepeat ? " (repeat)" : "");
        pendingArrowIsRepeat = false;
      }
      sentArrow = arrow;
    }
    if (action && action != sentAction) {
      pendingAction = 0;
      actionPressedAt = now;
    }
    sentAction = action;
  }

  if (!hid::ready(hid::Report::Consumer)) {
    pendingConsumer = sentConsumer = 0;
    return;
  }
  const uint8_t consumer = tapUsage(sentConsumer, pendingConsumer, now - consumerPressedAt);
  if (consumer != sentConsumer && hid::consumer(consumer)) {
    if (consumer) {
      pendingConsumer = 0;
      consumerPressedAt = now;
    }
    sentConsumer = consumer;
  }
}

void logKeyboardArming(bool bluetoothReady, bool neutralPending, bool centered,
                       int rawX, int rawY, uint32_t now) {
  static int lastMask = -1;
  static uint32_t lastLog = 0;
  const bool clickHeld = click.candidate || click.down;
  const bool modeHeld = mode.candidate || mode.down;
  const bool secondaryHeld = secondary.candidate || secondary.down;
  const int mask = (!bluetoothReady ? 1 : 0) | (neutralPending ? 2 : 0) |
                   (!centered ? 4 : 0) | (clickHeld ? 8 : 0) |
                   (modeHeld ? 16 : 0) | (secondaryHeld ? 32 : 0);
  if (mask == lastMask && (!mask || now - lastLog < 1000)) return;
  lastMask = mask;
  lastLog = now;
  Serial.printf("[%lu] Keyboard %s%s%s%s%s%s%s | ADC X=%d Y=%d GPIO6 raw=%s stable=%s\n",
                now, mask ? "waiting:" : "armed", bluetoothReady ? "" : " BLE keyboard not ready;",
                neutralPending ? " neutral report pending;" : "", centered ? "" : " stick off center;",
                clickHeld ? " GPIO6 held;" : "", modeHeld ? " GPIO5 held;" : "",
                secondaryHeld ? " GPIO10 held;" : "", rawX, rawY,
                click.candidate ? "LOW" : "HIGH", click.down ? "pressed" : "released");
}
}

void setup() {
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
  // Logs are best effort. A closed monitor must never stall input processing.
  Serial.setTxTimeoutMs(0);
#endif
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);
  batterySense::begin();
  pinMode(click.pin, INPUT_PULLUP);
  pinMode(mode.pin, INPUT_PULLUP);
  pinMode(secondary.pin, INPUT_PULLUP);
  if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO) {
    if (resumeIdleMode) mouseMode = savedMouseMode;
    mode.candidate = mode.down = digitalRead(mode.pin) == LOW;
    mode.changedAt = millis();
  }
  resumeIdleMode = false;
  feedbackSettings::load();
  statusLed::begin(millis(), esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_UNDEFINED);
  controlSettings::load();
  controls = controlSettings::get();
  stickRotation.setDegrees(controls.orientationDegrees);
  keyboardProfiles::load();
  profiles = keyboardProfiles::get();
  deadZone = kFullDeflection * controls.deadZonePercent / 100;
  releaseZone = deadZone / 2;
  powerSettings::load();
  idleTimeoutSeconds = powerSettings::idleTimeoutSeconds();
  sleepCheck::reportWake();
  Serial.printf("GPIO6 initial raw=%s\n", digitalRead(click.pin) == HIGH ? "HIGH" : "LOW");
  if (hid::begin(kName)) Serial.println(mouseMode ? "Mode: mouse" : "Mode: keyboard");
  else Serial.println("BLE initialization failed");
  connectedPower::begin();
  lastActivityAt = millis();
}

void loop() {
  delay(millis() - lastActivityAt >= kSlowPollAfterMs ? kIdlePollMs : kFastPollMs);
  const auto sleepRequest = sleepCheck::readCommand();
  if (sleepRequest != sleepCheck::Request::None) {
    armed = false;
    needsNeutral = true;
    if (neutralize()) {
      sleepCheck::run(sleepRequest, kName);
      // Consume GPIO5 as wake only. Its release rearms input.
      mode.candidate = mode.down = digitalRead(mode.pin) == LOW;
      mode.changedAt = millis();
      modePressTracked = false;
      lastActivityAt = millis();
    } else {
      Serial.println("Sleep check: retry after reports release");
    }
    return;
  }
  const uint32_t now = millis();
  const auto feedback = feedbackSettings::get();
  if (batterySense::poll(now)) {
    lastActivityAt = now;
    statusLed::activity(now);
    Serial.printf("Battery captured: %u mV\n", unsigned(batterySense::lastMillivolts()));
  }
  hid::refreshBatteryLevel();
  const bool clicked = click.update(now);
  const bool secondaryClicked = secondary.update(now);
  if (mode.update(now)) {
    modePressTracked = true;
    modeWasHeld = false;
    modePressedAt = now;
    modeHoldMs = feedback.holdMs;
  }
  if (modePressTracked && mode.down && mode.candidate && !modeWasHeld &&
      now - modePressedAt >= modeHoldMs) {
    modeWasHeld = true;
    hid::openDiscovery(now, feedback.discoverySeconds);
  }
  if (modePressTracked && !mode.down && !mode.candidate) {
    modePressTracked = false;
    if (!modeWasHeld) {
      armed = false;
      needsNeutral = true;
      mouseMode = !mouseMode;
      profileIndex = 0;
      statusLed::modeChanged(now, mouseMode);
      Serial.println(mouseMode ? "Mode: mouse" : "Mode: keyboard");
    }
  }

  hid::maintainDiscovery(now);
  if (needsNeutral && neutralize()) needsNeutral = false;
  const bool bluetoothReady = hid::ready(mouseMode ? hid::Report::Mouse : hid::Report::Keyboard);
  if (!bluetoothReady) armed = false;
  const int rawX = analogRead(pins::kJoystickX);
  const int rawY = analogRead(pins::kJoystickY);
  settingsService::sample(rawX, rawY);
  const bool controlsHeld = click.candidate || click.down || secondary.candidate || secondary.down ||
                            mode.candidate || mode.down;
  const auto latest = controlSettings::get();
  const bool reportHeld = sentArrow || pendingArrow || sentAction || pendingAction ||
                          sentConsumer || pendingConsumer || pendingShortcut || previousMouseButtons;
  if (latest.revision != controls.revision && !controlsHeld && (!armed || !reportHeld)) {
    const auto nextX = latest.x, nextY = latest.y;
    const int nextCenterZone = kFullDeflection * latest.deadZonePercent / 200;
    const int nextXValue = scaledAxis(rawX - nextX.center, nextX.center - nextX.minimum,
                                     nextX.maximum - nextX.center);
    const int nextYValue = scaledAxis(rawY - nextY.center, nextY.center - nextY.minimum,
                                     nextY.maximum - nextY.center);
    if (max(abs(nextXValue), abs(nextYValue)) <= nextCenterZone) {
      // No held input to release. Swap settings without clearing HID state.
      controls = latest;
      stickRotation.setDegrees(controls.orientationDegrees);
      deadZone = kFullDeflection * controls.deadZonePercent / 100;
      releaseZone = deadZone / 2;
      repeatArrow = 0;
      repeatDirection = NoDirection;
      stickLatched = settlingAtCenter = false;
      lastActivityAt = now;
      Serial.println("Companion controls applied at center");
    }
  }
  const auto xAxis = controls.x, yAxis = controls.y;
  int x = scaledAxis(rawX - xAxis.center, xAxis.center - xAxis.minimum,
                          xAxis.maximum - xAxis.center);
  int y = scaledAxis(rawY - yAxis.center, yAxis.center - yAxis.minimum,
                          yAxis.maximum - yAxis.center);
  stickRotation.apply(x, y, kFullDeflection);
  const int deflection = max(abs(x), abs(y));
  const bool centered = deflection <= releaseZone;
  if (centered && !controlsHeld && !reportHeld) {
    const auto updatedProfiles = keyboardProfiles::get();
    if (updatedProfiles.revision != profiles.revision) {
      profiles = updatedProfiles;
      profileIndex = 0;
      pendingShortcut = 0;
      Serial.println("Keyboard profiles synced; Default selected");
    }
  }
  if (centered) activityDeflected = false;
  if (clicked || secondaryClicked || (!activityDeflected && deflection > deadZone)) {
    statusLed::activity(now);
    if (deflection > deadZone) activityDeflected = true;
  }
  statusLed::update(now, hid::isDiscovering(), feedback);
  const uint32_t configuredTimeout = powerSettings::idleTimeoutSeconds();
  if (configuredTimeout != idleTimeoutSeconds || controlsHeld || deflection > deadZone) {
    idleTimeoutSeconds = configuredTimeout;
    lastActivityAt = now;
  }
  if (idleTimeoutSeconds && now - lastActivityAt >= idleTimeoutSeconds * 1000UL) {
    armed = false;
    needsNeutral = true;
    if (neutralize()) {
      savedMouseMode = mouseMode;
      resumeIdleMode = true;
      sleepCheck::run(sleepCheck::Request::IdleDeep, kName);
      resumeIdleMode = false; // Returns only if deep sleep was not entered.
    }
    lastActivityAt = millis();
    return;
  }
  if (!armed) {
    profilePressTracked = false;
    if (bluetoothReady && !needsNeutral && centered && !controlsHeld) {
      armed = neutralize();
      needsNeutral = !armed;
    }
    if (!mouseMode) logKeyboardArming(bluetoothReady, needsNeutral, centered, rawX, rawY, now);
    return;
  }

  if (mouseMode) updateMouse(x, y, now);
  else {
    updateProfileButton(secondaryClicked, now);
    updateKeyboard(x, y, clicked, now);
  }
}
