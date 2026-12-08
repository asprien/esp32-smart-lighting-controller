#pragma once

#include "BoardConfig.h"
#include "FirmwareController.h"

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace three_lamp {
inline constexpr std::uint32_t kSessionDurationUs = 120000000;
inline constexpr std::uint32_t kHalfCycleUs = 10000;
inline constexpr std::uint32_t kMinLeadUs = 200;
inline constexpr std::uint32_t kMaxReferenceAgeUs = 3000;
// The latest allowed validation age plus the required timer lead. This is a
// physical gate cap, not a measured AC-zero phase correction.
inline constexpr std::uint32_t kMinPhysicalDelayUs = kMaxReferenceAgeUs + kMinLeadUs;

enum class PlanResult { Ready, PastDue, StaleReference, OutsideHalfCycle };
struct GatePlan {
  PlanResult result;
  std::uint32_t waitUs;
  std::uint32_t dueUs;
};

inline std::uint32_t effectiveDelayUs(std::uint32_t requestedDelayUs) {
  return requestedDelayUs < kMinPhysicalDelayUs ? kMinPhysicalDelayUs : requestedDelayUs;
}

inline bool maySchedule(std::size_t channel, const lighting::ChannelState& state,
                        const lighting::ChannelOutput& output) {
  if (channel >= BoardConfig::kChannelCount || state.mode == lighting::Mode::Off ||
      output.rmsCommand <= 0.0f ||
      (state.mode == lighting::Mode::Manual && state.manualCommandPercent == 0)) return false;
  return effectiveDelayUs(output.triggerDelayUs) + BoardConfig::kGatePulseWidthUs < kHalfCycleUs;
}

inline GatePlan planVerifiedGate(std::uint32_t referenceUs, std::uint32_t nowUs,
                                 std::uint32_t requestedDelayUs) {
  const std::uint32_t delayUs = effectiveDelayUs(requestedDelayUs);
  const std::uint32_t dueUs = referenceUs + delayUs;
  if (delayUs + BoardConfig::kGatePulseWidthUs >= kHalfCycleUs)
    return {PlanResult::OutsideHalfCycle, 0, dueUs};
  const std::uint32_t ageUs = nowUs - referenceUs;
  if (ageUs > kMaxReferenceAgeUs)
    return {PlanResult::StaleReference, 0, dueUs};
  if (delayUs <= ageUs || delayUs - ageUs < kMinLeadUs)
    return {PlanResult::PastDue, 0, dueUs};
  return {PlanResult::Ready, delayUs - ageUs, dueUs};
}

inline double maxIdealRmsPercent() {
  constexpr double pi = 3.14159265358979323846;
  const double alpha = pi * kMinPhysicalDelayUs / kHalfCycleUs;
  return 100.0 * std::sqrt(1.0 - alpha / pi + std::sin(2.0 * alpha) / (2.0 * pi));
}
}  // namespace three_lamp
