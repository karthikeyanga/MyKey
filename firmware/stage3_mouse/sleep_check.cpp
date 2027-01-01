#include "sleep_check.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <stdlib.h>
#include "../stage1_input/config.h"
#include "hid.h"
#include "status_led.h"
#include "power_settings.h"

namespace {
constexpr auto kWakePin = static_cast<gpio_num_t>(pins::kButton1);
constexpr uint64_t kFallbackUs = 20ULL * 1000000;
constexpr uint64_t kTimerTestUs = 8ULL * 1000000;

bool check(esp_err_t result, const char *operation) {
  if (result == ESP_OK) return true;
  Serial.printf("Sleep check: %s failed: %s\n", operation, esp_err_to_name(result));
  return false;
}

void clearWakeSources(bool light) {
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  if (light) gpio_wakeup_disable(kWakePin);
}

void reportTimeout() {
  Serial.printf("Power: idle deep sleep timeout=%lu s (0 disables)\n",
                static_cast<unsigned long>(powerSettings::idleTimeoutSeconds()));
}

void applyTimeoutCommand(char *value) {
  while (*value == ' ' || *value == '\t') ++value;
  if (*value == '\0') {
    reportTimeout();
    return;
  }
  char *end;
  const unsigned long seconds = strtoul(value, &end, 10);
  while (*end == ' ' || *end == '\t') ++end;
  if (*value < '0' || *value > '9' || *end || seconds > powerSettings::kMaxIdleSeconds ||
      !powerSettings::setIdleTimeoutSeconds(seconds)) {
    Serial.println("Power: use P 0 or P <30-86400 seconds>; setting must save successfully");
    return;
  }
  reportTimeout();
}
}

sleepCheck::Request sleepCheck::readCommand() {
  if (!Serial.available()) return Request::None;
  static char timeoutValue[12];
  static size_t length = 0;
  static bool readingTimeout = false;
  static bool overflow = false;
  const int input = Serial.read();
  if (readingTimeout) {
    if (input == '\n' || input == '\r') {
      timeoutValue[length] = '\0';
      if (overflow) Serial.println("Power: timeout command too long");
      else applyTimeoutCommand(timeoutValue);
      readingTimeout = false;
    } else if (length < sizeof(timeoutValue) - 1) {
      timeoutValue[length++] = static_cast<char>(input);
    } else {
      overflow = true;
    }
    return Request::None;
  }
  switch (input) {
    case 'L': return Request::Light;
    case 'D': return Request::Deep;
    case 'T': return Request::DeepTimer;
    case 'W': reportWake(); return Request::None;
    case 'P': readingTimeout = true; length = 0; overflow = false; return Request::None;
    default: return Request::None;
  }
}

void sleepCheck::reportWake() {
  const auto cause = esp_sleep_get_wakeup_cause();
  const char *reason = cause == ESP_SLEEP_WAKEUP_TIMER ? "timer" :
                       cause == ESP_SLEEP_WAKEUP_GPIO ? "GPIO" : "other or cold boot";
  Serial.printf("Sleep check: wake=%s (%d)\n", reason, static_cast<int>(cause));
}

void sleepCheck::run(Request request, const char *deviceName) {
  const bool light = request == Request::Light;
  const bool idle = request == Request::IdleDeep;
  const bool buttonWake = request != Request::DeepTimer;
  if (buttonWake && digitalRead(kWakePin) == LOW) {
    Serial.println("Sleep check: release GPIO5 before starting");
    return;
  }

  bool configured = idle || check(esp_sleep_enable_timer_wakeup(buttonWake ? kFallbackUs : kTimerTestUs), "timer wake");
  if (configured && buttonWake) {
    if (light) {
      configured = check(gpio_wakeup_enable(kWakePin, GPIO_INTR_LOW_LEVEL), "GPIO5 level") &&
                   check(esp_sleep_enable_gpio_wakeup(), "light sleep GPIO wake");
    } else {
      configured = check(esp_deep_sleep_enable_gpio_wakeup(1ULL << kWakePin, ESP_GPIO_WAKEUP_GPIO_LOW),
                         "deep sleep GPIO wake");
    }
  }
  if (!configured || !hid::stop()) {
    if (configured) Serial.println("Sleep check: BLE shutdown failed");
    clearWakeSources(light);
    return;
  }

  Serial.printf("%s: entering %s sleep (%s)\n", idle ? "Idle timeout" : "Sleep check",
                light ? "light" : "deep", idle ? "GPIO5" : buttonWake ? "GPIO5 or 20 s timer" : "8 s timer");
  statusLed::off();
  if (!idle) delay(100); // Leave time for the manual diagnostic log to reach USB.
  if (light) {
    if (check(esp_light_sleep_start(), "light sleep entry")) reportWake();
  } else {
    check(esp_deep_sleep_try_to_start(), "deep sleep entry");
  }

  // Light sleep resumes here. Deep sleep resumes through setup() instead.
  clearWakeSources(light);
  if (!hid::begin(deviceName)) Serial.println("Sleep check: BLE restart failed");
}
