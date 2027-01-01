#include <Arduino.h>
#include "config.h"

namespace {
constexpr uint32_t kSampleIntervalMs = 100;
constexpr uint32_t kDebounceMs = 30;

struct DebouncedInput {
  uint8_t pin;
  bool stableHigh;
  bool candidateHigh;
  uint32_t candidateSince;
};

DebouncedInput buttons[] = {
    {pins::kJoystickSwitch, true, true, 0},
    {pins::kButton1, true, true, 0},
    {pins::kButton2, true, true, 0},
};
uint32_t lastSample = 0;

bool pressed(DebouncedInput &input, uint32_t now) {
  const bool reading = digitalRead(input.pin);
  if (reading != input.candidateHigh) {
    input.candidateHigh = reading;
    input.candidateSince = now;
  }
  if (input.stableHigh != input.candidateHigh &&
      now - input.candidateSince >= kDebounceMs) {
    input.stableHigh = input.candidateHigh;
  }
  return !input.stableHigh;  // Inputs use internal pull-ups; pressed is LOW.
}

const char *axisDirection(int value, int center) {
  const int delta = value - center;
  if (delta < -calibration::kDeadZone) return "-";
  if (delta > calibration::kDeadZone) return "+";
  return "0";
}
}  // namespace

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  analogSetPinAttenuation(pins::kJoystickX, ADC_11db);
  analogSetPinAttenuation(pins::kJoystickY, ADC_11db);
  pinMode(pins::kJoystickSwitch, INPUT_PULLUP);
  pinMode(pins::kButton1, INPUT_PULLUP);
  pinMode(pins::kButton2, INPUT_PULLUP);
  const uint32_t now = millis();
  for (auto &button : buttons) {
    button.stableHigh = button.candidateHigh = digitalRead(button.pin);
    button.candidateSince = now;
  }
  Serial.println("ms,x_raw,y_raw,x_dir,y_dir,joy_sw,button1,button2");
}

void loop() {
  const uint32_t now = millis();
  if (now - lastSample < kSampleIntervalMs) return;
  lastSample = now;

  const int x = analogRead(pins::kJoystickX);
  const int y = analogRead(pins::kJoystickY);
  Serial.printf("%lu,%d,%d,%s,%s,%d,%d,%d\n",
                static_cast<unsigned long>(now), x, y,
                axisDirection(x, calibration::kCenterX),
                axisDirection(y, calibration::kCenterY),
                pressed(buttons[0], now), pressed(buttons[1], now),
                pressed(buttons[2], now));
}
