#pragma once
#include <stdint.h>

namespace powerSettings {
constexpr uint32_t kDefaultIdleSeconds = 15 * 60;
constexpr uint32_t kMinIdleSeconds = 30;
constexpr uint32_t kMaxIdleSeconds = 24 * 60 * 60;

void load();
uint32_t idleTimeoutSeconds();
bool setIdleTimeoutSeconds(uint32_t seconds);
}
