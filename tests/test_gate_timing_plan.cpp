#include "BoardConfig.h"
#include "FirmwareController.h"

#include <cassert>
#include <cstdio>

int main() {
  static_assert(!BoardConfig::kEnablePhysicalGateOutputs);
  static_assert(BoardConfig::kGatePulseWidthUs == 100);
  constexpr int angles[] = {30, 60, 90, 120, 150};
  constexpr std::uint32_t expected[] = {1667, 3333, 5000, 6667, 8333};
  for (std::size_t i = 0; i < 5; ++i) {
    const auto delay = lighting::delayForAngle(static_cast<float>(angles[i]));
    assert(delay == expected[i]);
    assert(delay + BoardConfig::kGatePulseWidthUs < 10000);
    if (i) assert(delay > expected[i - 1]);
  }
  std::puts("Gate timing plan passed: locked main firmware, five delays, 100 us pulses within 10 ms.");
}
