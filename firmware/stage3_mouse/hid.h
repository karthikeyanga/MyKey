#pragma once
#include <stdint.h>

namespace hid {
enum class Report : uint8_t { Keyboard = 1, Mouse = 2, Consumer = 3 };
bool begin(const char *name);
bool stop();
void refreshBatteryLevel();
void maintainDiscovery(uint32_t now);
void openDiscovery(uint32_t now, uint16_t seconds);
void closeDiscovery();
bool isDiscovering();
bool ready(Report report);
bool keys(uint8_t arrow, uint8_t action);
bool mouse(uint8_t buttons, int8_t x, int8_t y);
bool consumer(uint8_t bits);
}
