#pragma once
#include "feedback_settings.h"

namespace statusLed {
void begin(uint32_t now, bool coldBoot);
void activity(uint32_t now);
void modeChanged(uint32_t now, bool mouse);
void update(uint32_t now, bool discovering, const feedbackSettings::Config &settings);
void off();
}
