#pragma once

#include <cmath>
#include <cstddef>

namespace lighting {

// Relative, uncalibrated test signal shared by the host mock and ESP32 mock.
inline float mockRelativeLight(std::size_t channel, float seconds) {
  return 0.45f + 0.18f * std::sin(seconds * (0.5f + 0.12f * channel) + channel);
}

}  // namespace lighting
