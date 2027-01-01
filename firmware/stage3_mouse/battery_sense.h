#pragma once
#include <stdint.h>

namespace batterySense {
struct Reading {
  uint16_t adcMillivolts;
  uint16_t sampleId;
  uint16_t multiplier; // Multiplier in units of 0.0001.
  uint16_t batteryMillivolts() const;
};

void begin();
bool poll(uint32_t now);
Reading lastReading();
uint16_t lastMillivolts(); // Zero means no reading has been captured.
bool calibrate(uint16_t sampleId, uint16_t referenceMillivolts);
}
