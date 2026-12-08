#pragma once

#include "ThreeLampPolicy.h"

#include <cstddef>
#include <cstdint>

namespace hardware_pulse {
inline constexpr std::uint32_t kSafetyHighUs = 150;
inline constexpr std::uint32_t kReferencePeriodUs = 10000;
inline constexpr std::uint32_t kMaxDelayUs = 9700;

struct FramePlan {
  bool valid = false;
  std::uint32_t ageUs = 0;
  std::uint32_t compareOnUs[BoardConfig::kChannelCount]{};
  std::uint32_t compareOffUs[BoardConfig::kChannelCount]{};
};

// All channels share one one-shot timer. Reject the entire frame if any
// selected channel is past due or the reference is stale; zero means OFF.
inline FramePlan plan(std::uint32_t referenceUs, std::uint32_t nowUs,
                      const std::uint32_t (&delayUs)[BoardConfig::kChannelCount]) {
  FramePlan result{};
  result.ageUs = nowUs - referenceUs;
  if (result.ageUs > three_lamp::kMaxReferenceAgeUs ||
      BoardConfig::kGatePulseWidthUs > kSafetyHighUs) return result;
  bool any = false;
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
    if (!delayUs[i]) continue;
    any = true;
    if (delayUs[i] < three_lamp::kMinPhysicalDelayUs ||
        delayUs[i] > kMaxDelayUs ||
        delayUs[i] + kSafetyHighUs >= kReferencePeriodUs) return result;
    const auto one = three_lamp::planVerifiedGate(referenceUs, nowUs, delayUs[i]);
    if (one.result != three_lamp::PlanResult::Ready) return result;
    result.compareOnUs[i] = delayUs[i];
    result.compareOffUs[i] = delayUs[i] + BoardConfig::kGatePulseWidthUs;
  }
  result.valid = any;
  return result;
}
}  // namespace hardware_pulse
