#pragma once

#include <cstdint>

namespace gate_pulse {

struct SoftwareBounds {
  std::uint32_t lowerUs;
  std::uint32_t upperUs;
};

// micros() wraps naturally. These bound the software GPIO write calls, not
// the voltage transition at the external pin.
constexpr SoftwareBounds bounds(std::uint32_t riseBeforeUs,
                                std::uint32_t riseAfterUs,
                                std::uint32_t fallBeforeUs,
                                std::uint32_t fallAfterUs) {
  return {fallBeforeUs - riseAfterUs, fallAfterUs - riseBeforeUs};
}

constexpr bool mustClose(SoftwareBounds width, std::uint32_t limitUs) {
  return width.upperUs > limitUs;
}

constexpr bool definitelyOver(SoftwareBounds width, std::uint32_t limitUs) {
  return width.lowerUs > limitUs;
}

constexpr bool alarmMatches(std::uint64_t callbackAlarm,
                            std::uint64_t expectedAlarm) {
  return callbackAlarm == expectedAlarm;
}

}  // namespace gate_pulse
