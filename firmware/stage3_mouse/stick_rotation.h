#pragma once
#include <algorithm>
#include <cmath>
#include <stdint.h>

class StickRotation {
 public:
  void setDegrees(uint16_t degrees) {
    switch (degrees) {
      case 0: cosine_ = 1; sine_ = 0; return;
      case 90: cosine_ = 0; sine_ = 1; return;
      case 180: cosine_ = -1; sine_ = 0; return;
      case 270: cosine_ = 0; sine_ = -1; return;
    }
    constexpr float kRadiansPerDegree = 0.01745329252f;
    const float radians = degrees * kRadiansPerDegree;
    cosine_ = std::cos(radians);
    sine_ = std::sin(radians);
  }

  void apply(int &x, int &y, int limit) const {
    if (sine_ == 0 && cosine_ == 1) return;
    // Positive angles rotate clockwise because display coordinates grow down.
    float rotatedX = x * cosine_ - y * sine_;
    float rotatedY = x * sine_ + y * cosine_;
    const float peak = std::max(std::abs(rotatedX), std::abs(rotatedY));
    if (peak > limit) {
      const float scale = limit / peak;
      rotatedX *= scale;
      rotatedY *= scale;
    }
    x = std::lround(rotatedX);
    y = std::lround(rotatedY);
  }

 private:
  float cosine_ = 1;
  float sine_ = 0;
};
