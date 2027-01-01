#pragma once
#include <stdint.h>

namespace batterySense {
void begin();
bool poll(uint32_t now);
uint16_t lastMillivolts(); // Zero means no reading has been captured.
}
