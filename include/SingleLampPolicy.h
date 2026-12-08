#pragma once

#include "BoardConfig.h"
#include "FirmwareController.h"

#include <cstddef>
#include <cstdint>

namespace single_lamp {
inline constexpr std::size_t kPhysicalChannel = 0;
inline constexpr std::uint32_t kSessionDurationUs = 120000000;
inline constexpr std::uint32_t kHalfCycleUs = 10000;
// RMT completes only after the HIGH pulse and 1.5 ms LOW idle. A gate
// deadline already passed at validation must never fire immediately.
inline constexpr std::uint32_t kMinGateLeadUs = 200;
inline constexpr std::uint32_t kMaxReferenceAgeAtScheduleUs = 3000;

enum class GatePlanResult { Ready, PastDue, StaleReference, OutsideHalfCycle };
struct GatePlan {
  GatePlanResult result;
  std::uint32_t waitUs;
  std::uint32_t dueUs;
};

inline GatePlan planVerifiedGate(std::uint32_t referenceUs, std::uint32_t nowUs,
                                 std::uint32_t delayUs) {
  const std::uint32_t dueUs = referenceUs + delayUs;
  if (delayUs + BoardConfig::kGatePulseWidthUs >= kHalfCycleUs)
    return {GatePlanResult::OutsideHalfCycle, 0, dueUs};
  const std::uint32_t ageUs = nowUs - referenceUs;
  if (ageUs > kMaxReferenceAgeAtScheduleUs)
    return {GatePlanResult::StaleReference, 0, dueUs};
  if (delayUs <= ageUs || delayUs - ageUs < kMinGateLeadUs)
    return {GatePlanResult::PastDue, 0, dueUs};
  return {GatePlanResult::Ready, delayUs - ageUs, dueUs};
}

inline bool maySchedule(std::size_t channel, const lighting::ChannelState& state,
                        const lighting::ChannelOutput& output) {
  return channel == kPhysicalChannel && state.mode == lighting::Mode::Manual &&
         state.manualCommandPercent > 0 && output.rmsCommand > 0.0f &&
         output.triggerDelayUs + BoardConfig::kGatePulseWidthUs < kHalfCycleUs;
}
}  // namespace single_lamp
