#pragma once
#include <stdint.h>

namespace keyboard {
void begin(const char *name);
bool ready();
void send(uint8_t usage);
}
