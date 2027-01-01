#pragma once
#include <stdint.h>

// Provisional GPIO map from the project brief. Confirm the actual board
// revision and header labels before wiring. ESP32-C3 ADC1 is on GPIO0–GPIO4.
namespace pins {
constexpr uint8_t kJoystickX = 3;
constexpr uint8_t kJoystickY = 4;
constexpr uint8_t kJoystickSwitch = 6;
constexpr uint8_t kButton1 = 5;
constexpr uint8_t kButton2 = 10;
constexpr uint8_t kBatterySense = 0;
}  // namespace pins

// Measured resting centers for the Stage 1 joystick. Recalibrate if replaced.
namespace calibration {
constexpr int kMinX = 22;
constexpr int kCenterX = 2156;
constexpr int kMaxX = 4095;
constexpr int kMinY = 0;
constexpr int kCenterY = 2120;
constexpr int kMaxY = 4095;
constexpr int kDeadZone = 350;
}  // namespace calibration
