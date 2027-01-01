#include <Arduino.h>
#include "../stage1_input/config.h"
#include "keyboard.h"

namespace {
constexpr char kDeviceName[] = "MyKey";
constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kTapMs = 45;
constexpr int kReleaseZone = calibration::kDeadZone / 2;

enum class Direction { Center, Left, Right, Up, Down };

struct Button {
  uint8_t pin;
  bool stable = false;
  bool candidate = false;
  uint32_t changedAt = 0;

  bool update(uint32_t now) {
    const bool down = digitalRead(pin) == LOW;
    if (down != candidate) {
      candidate = down;
      changedAt = now;
    }
    if (stable == candidate || now - changedAt < kDebounceMs) return false;
    stable = candidate;
    return stable;
  }
};

Button click{pins::kJoystickSwitch};
Button volume{pins::kButton1};
Button pages{pins::kButton2};
bool stickLatched = true;
bool armed = false;
bool tapping = false;
uint32_t tappedAt;

void tap(uint8_t usage, uint32_t now) {
  if (tapping) keyboard::send(0);
  keyboard::send(usage);
  tappedAt = now;
  tapping = true;
  Serial.printf("HID key 0x%02x\n", usage);
}

Direction readDirection(bool &centered) {
  const int x = analogRead(pins::kJoystickX) - calibration::kCenterX;
  const int y = analogRead(pins::kJoystickY) - calibration::kCenterY;
  centered = abs(x) <= kReleaseZone && abs(y) <= kReleaseZone;
  if (stickLatched || max(abs(x), abs(y)) <= calibration::kDeadZone) {
    return Direction::Center;
  }
  if (abs(x) >= abs(y)) return x < 0 ? Direction::Left : Direction::Right;
  return y < 0 ? Direction::Up : Direction::Down;
}
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  analogSetPinAttenuation(pins::kJoystickX, ADC_11db);
  analogSetPinAttenuation(pins::kJoystickY, ADC_11db);
  for (const Button *button : {&click, &volume, &pages}) {
    pinMode(button->pin, INPUT_PULLUP);
  }
  keyboard::begin(kDeviceName);
}

void loop() {
  delay(5);
  const uint32_t now = millis();
  const bool clicked = click.update(now);
  volume.update(now);
  pages.update(now);

  bool centered;
  const Direction direction = readDirection(centered);
  if (!keyboard::ready()) {
    armed = false;
    stickLatched = true;
    tapping = false;
    return;
  }
  if (!armed) {
    armed = centered && !click.candidate && !volume.candidate && !pages.candidate;
    if (armed) keyboard::send(0);
    return;
  }
  if (tapping && now - tappedAt >= kTapMs) {
    keyboard::send(0);
    tapping = false;
  }
  if (centered) stickLatched = false;
  if (direction != Direction::Center) stickLatched = true;

  if (clicked) {
    tap(pages.stable ? 0x29 : 0x28, now); // Escape or Enter.
  } else if (direction == Direction::Left || direction == Direction::Right) {
    tap(direction == Direction::Left ? 0x50 : 0x4F, now);
  } else if (direction == Direction::Up || direction == Direction::Down) {
    const bool up = direction == Direction::Up;
    if (pages.stable) {
      tap(up ? 0x4B : 0x4E, now); // Page Up or Page Down.
    } else if (volume.stable) {
      tap(up ? 0x80 : 0x81, now); // Keyboard Volume Up or Down.
    } else {
      tap(up ? 0x52 : 0x51, now);
    }
  }
}
