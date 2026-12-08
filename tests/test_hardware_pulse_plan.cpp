#include "HardwarePulsePlan.h"

#include <cassert>
#include <cstdint>

int main() {
  static_assert(BoardConfig::kGatePulseWidthUs == 100);
  static_assert(hardware_pulse::kSafetyHighUs == 150);
  const std::uint32_t staggered[3]{3200, 5000, 7500};
  auto plan = hardware_pulse::plan(100000, 100600, staggered);
  assert(plan.valid && plan.ageUs == 600);
  for (int i = 0; i < 3; ++i)
    assert(plan.compareOffUs[i] - plan.compareOnUs[i] == 100);
  for (int i = 0; i < 3; ++i)
    assert(plan.compareOnUs[i] + hardware_pulse::kSafetyHighUs <
           hardware_pulse::kReferencePeriodUs);
  assert(plan.compareOnUs[0] < plan.compareOnUs[1] &&
         plan.compareOnUs[1] < plan.compareOnUs[2]);

  const std::uint32_t simultaneous[3]{4000, 4000, 4000};
  plan = hardware_pulse::plan(100000, 100600, simultaneous);
  assert(plan.valid && plan.compareOnUs[0] == plan.compareOnUs[1] &&
         plan.compareOnUs[1] == plan.compareOnUs[2]);

  const std::uint32_t oneOff[3]{0, 5000, 0};
  plan = hardware_pulse::plan(100000, 100600, oneOff);
  assert(plan.valid && plan.compareOnUs[0] == 0 && plan.compareOnUs[2] == 0);

  const std::uint32_t allOff[3]{};
  assert(!hardware_pulse::plan(100000, 100600, allOff).valid);
  assert(!hardware_pulse::plan(100000, 103001, staggered).valid); // stale
  assert(!hardware_pulse::plan(100000, 103001, simultaneous).valid);
  assert(!hardware_pulse::plan(100000, 103100, staggered).valid); // past due
  const std::uint32_t tooEarly[3]{3199, 5000, 7500};
  assert(!hardware_pulse::plan(100000, 100600, tooEarly).valid);
  const std::uint32_t tooLate[3]{3200, 5000, 9900};
  assert(!hardware_pulse::plan(100000, 100600, tooLate).valid);
  const std::uint32_t maximum[3]{9700, 0, 0};
  assert(hardware_pulse::plan(100000, 100600, maximum).valid);
  const std::uint32_t overMaximum[3]{9701, 0, 0};
  assert(!hardware_pulse::plan(100000, 100600, overMaximum).valid);

  const std::uint32_t wrapped = UINT32_MAX - 1000;
  plan = hardware_pulse::plan(wrapped, wrapped + 600, staggered);
  assert(plan.valid && plan.ageUs == 600);
}
