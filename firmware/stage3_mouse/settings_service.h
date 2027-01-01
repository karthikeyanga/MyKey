#pragma once
#include <stdint.h>

class NimBLEServer;
namespace settingsService {
constexpr char kUuid[] = "7fdc0001-9c13-49cf-8e97-a58d6434abfe";
bool add(NimBLEServer *server);
void announceChanges();
void sample(uint16_t x, uint16_t y);
}
