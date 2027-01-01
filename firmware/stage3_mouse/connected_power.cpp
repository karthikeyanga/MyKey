#include "connected_power.h"

#include <Arduino.h>
#include <esp_pm.h>
#include <sdkconfig.h>

void connectedPower::begin() {
#if CONFIG_PM_ENABLE && CONFIG_FREERTOS_USE_TICKLESS_IDLE && CONFIG_BT_CTRL_MODEM_SLEEP
  const esp_pm_config_t config = {
      .max_freq_mhz = 160,
      .min_freq_mhz = 40,
      .light_sleep_enable = true,
  };
  const esp_err_t result = esp_pm_configure(&config);
  if (result == ESP_OK) {
    Serial.println("Power: BLE modem sleep and automatic light sleep enabled");
  } else {
    Serial.printf("Power: automatic light sleep configuration failed: %s\n", esp_err_to_name(result));
  }
#else
  Serial.println("Power: connected sleep unavailable in this build; idle deep sleep is supported");
#endif
}
