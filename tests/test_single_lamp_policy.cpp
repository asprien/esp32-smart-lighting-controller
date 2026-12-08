#include "SingleLampPolicy.h"

#include <cassert>
#include <cstdio>
#include <initializer_list>

int main() {
  static_assert(!BoardConfig::kEnablePhysicalGateOutputs);
  static_assert(BoardConfig::kTriacGateDriverOutputs[0] == 25);
  static_assert(BoardConfig::kTriacGateDriverOutputs[1] == 26);
  static_assert(BoardConfig::kTriacGateDriverOutputs[2] == 23);
  static_assert(BoardConfig::kGatePulseWidthUs == 100);
  static_assert(single_lamp::kSessionDurationUs == 120000000);
  using single_lamp::GatePlanResult;
  auto plan = single_lamp::planVerifiedGate(10000, 12000, 5000);
  assert(plan.result == GatePlanResult::Ready && plan.waitUs == 3000 && plan.dueUs == 15000);
  assert(single_lamp::planVerifiedGate(10000, 12000, 0).result == GatePlanResult::PastDue);
  assert(single_lamp::planVerifiedGate(10000, 12000, 1667).result == GatePlanResult::PastDue);
  assert(single_lamp::planVerifiedGate(10000, 14800, 5000).result == GatePlanResult::StaleReference);
  assert(single_lamp::planVerifiedGate(10000, 12799, 3000).result == GatePlanResult::Ready);
  assert(single_lamp::planVerifiedGate(10000, 12801, 3000).result == GatePlanResult::PastDue);
  assert(single_lamp::planVerifiedGate(10000, 12000, 2000).result == GatePlanResult::PastDue);
  assert(single_lamp::planVerifiedGate(10000, 14801, 5000).result == GatePlanResult::StaleReference);
  assert(single_lamp::planVerifiedGate(10000, 14800, 9800).result == GatePlanResult::StaleReference);
  assert(single_lamp::planVerifiedGate(10000, 12000, 9900).result == GatePlanResult::OutsideHalfCycle);
  assert(single_lamp::planVerifiedGate(0xfffffff0U, 0x7c0U, 5000).result == GatePlanResult::Ready);

  lighting::FirmwareController controller;
  for (std::size_t channel = 0; channel < BoardConfig::kChannelCount; ++channel) {
    assert(!single_lamp::maySchedule(channel, *controller.core().getChannel(channel),
                                     *controller.output(channel)));
  }
  controller.core().setMode(0, lighting::Mode::Manual);
  for (int percent : {25, 50, 75, 100}) {
    controller.core().setManualCommandPercent(0, percent);
    controller.update(2.0f);
    const auto* state = controller.core().getChannel(0);
    const auto* output = controller.output(0);
    assert(single_lamp::maySchedule(0, *state, *output));
    assert(!single_lamp::maySchedule(1, *state, *output));
    assert(!single_lamp::maySchedule(2, *state, *output));
  }
  // A 0% web command must suppress a residual ramped output immediately.
  controller.core().setManualCommandPercent(0, 0);
  assert(controller.output(0)->rmsCommand > 0.0f);
  assert(!single_lamp::maySchedule(0, *controller.core().getChannel(0),
                                   *controller.output(0)));
  controller.core().setMode(0, lighting::Mode::Automatic);
  controller.update(2.0f);
  assert(!single_lamp::maySchedule(0, *controller.core().getChannel(0),
                                   *controller.output(0)));
  controller.core().setMode(0, lighting::Mode::Off);
  assert(!single_lamp::maySchedule(0, *controller.core().getChannel(0),
                                   *controller.output(0)));
  std::puts("Single-lamp policy: CH1 MANUAL 25/50/75/100 only, 0/OFF/AUTO and CH2/CH3 blocked.");
}
