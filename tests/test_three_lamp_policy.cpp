#include "BoardConfig.h"
#include "ControlService.h"
#include "ThreeLampPolicy.h"
#include "ZeroCrossRmtValidator.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

int main() {
  static_assert(!BoardConfig::kEnablePhysicalGateOutputs);
  static_assert(BoardConfig::kChannelCount == 3);
  static_assert(BoardConfig::kGatePulseWidthUs == 100);
  static_assert(three_lamp::kMinPhysicalDelayUs == 3200);
  static_assert(three_lamp::kSessionDurationUs == 120000000);
  assert(three_lamp::maxIdealRmsPercent() > 90.7 &&
         three_lamp::maxIdealRmsPercent() < 90.9);

  lighting::FirmwareController controller;
  for (std::size_t i = 0; i < 3; ++i)
    assert(!three_lamp::maySchedule(i, *controller.core().getChannel(i),
                                    *controller.output(i)));
  controller.core().setMode(0, lighting::Mode::Manual);
  controller.core().setManualCommandPercent(0, 25);
  controller.core().setMode(1, lighting::Mode::Automatic);
  controller.core().setTargetLightPercent(1, 100);
  controller.core().setMode(2, lighting::Mode::Manual);
  controller.core().setManualCommandPercent(2, 80);
  controller.update(2.0f);

  zero_cross::RmtValidator validator;
  constexpr zero_cross::RmtSegment pulse[] = {{470, true}, {1500, false}};
  for (std::uint32_t rise : {1000U, 11000U, 21000U})
    validator.onFrame(rise + 1990, pulse, 2, true, true);
  assert(validator.qualifiedSync(23000));
  three_lamp::GatePlan plans[3]{};
  for (std::size_t i = 0; i < 3; ++i) {
    const auto* state = controller.core().getChannel(i);
    const auto* output = controller.output(i);
    assert(three_lamp::maySchedule(i, *state, *output));
    plans[i] = three_lamp::planVerifiedGate(validator.lastRiseEstimateUs(), 23000,
                                            output->triggerDelayUs);
    assert(plans[i].result == three_lamp::PlanResult::Ready);
    assert(plans[i].dueUs == validator.lastRiseEstimateUs() +
                              three_lamp::effectiveDelayUs(output->triggerDelayUs));
  }
  assert(plans[0].dueUs != plans[1].dueUs);
  assert(plans[2].dueUs != plans[1].dueUs);
  assert(three_lamp::effectiveDelayUs(controller.output(1)->triggerDelayUs) == 3200);
  assert(three_lamp::planVerifiedGate(21020, 24020, 0).waitUs == 200);
  assert(three_lamp::planVerifiedGate(21020, 24221, 0).result ==
         three_lamp::PlanResult::StaleReference);
  // A 57 ms queue stall cannot turn an old, otherwise valid RMT pulse into
  // a gate alarm on any channel. Rechecking after timer setup also rejects a
  // reference that crosses the 3000 us boundary while it is being armed.
  for (std::size_t i = 0; i < 3; ++i) {
    const auto delay = controller.output(i)->triggerDelayUs;
    assert(three_lamp::planVerifiedGate(21020, 78020, delay).result ==
           three_lamp::PlanResult::StaleReference);
    assert(three_lamp::planVerifiedGate(21020, 24021, delay).result ==
           three_lamp::PlanResult::StaleReference);
  }
  assert(!validator.qualifiedSync(78020));

  lighting::FirmwareController simultaneous;
  for (std::size_t i : {0U, 1U}) {
    simultaneous.core().setMode(i, lighting::Mode::Manual);
    simultaneous.core().setManualCommandPercent(i, 50);
  }
  simultaneous.update(2.0f);
  const auto left = three_lamp::planVerifiedGate(21020, 23000,
                                                simultaneous.output(0)->triggerDelayUs);
  const auto right = three_lamp::planVerifiedGate(21020, 23000,
                                                 simultaneous.output(1)->triggerDelayUs);
  assert(left.result == three_lamp::PlanResult::Ready);
  assert(right.result == three_lamp::PlanResult::Ready && left.dueUs == right.dueUs);
  assert(!three_lamp::maySchedule(2, *simultaneous.core().getChannel(2),
                                  *simultaneous.output(2)));

  lighting::ControlService service(controller);
  lighting::PhysicalGateLimit limit{three_lamp::kMinPhysicalDelayUs,
                                     three_lamp::maxIdealRmsPercent()};
  char json[2048];
  assert(service.statusJson(json, sizeof(json), true, true, &limit));
  assert(std::strstr(json, "\"physicalMaxIdealRmsPercent\":90.77"));
  assert(std::strstr(json, "\"physicalAppliedDelayUs\":3200"));
  assert(std::strstr(json, "\"physicalLimited\":true"));
  assert(service.statusJson(json, sizeof(json), true, false));
  assert(!std::strstr(json, "physicalMaxIdealRmsPercent"));

  controller.core().setMode(1, lighting::Mode::Off);
  assert(!three_lamp::maySchedule(1, *controller.core().getChannel(1),
                                  *controller.output(1)));
  assert(three_lamp::maySchedule(0, *controller.core().getChannel(0),
                                 *controller.output(0)));
  assert(three_lamp::maySchedule(2, *controller.core().getChannel(2),
                                 *controller.output(2)));
  controller.core().setManualCommandPercent(0, 0);
  assert(!three_lamp::maySchedule(0, *controller.core().getChannel(0),
                                  *controller.output(0)));

  constexpr zero_cross::RmtSegment malformed[] = {{470, true}, {4, false},
                                                   {4, true}, {1500, false}};
  validator.onFrame(32990, malformed, 4, true, true);
  assert(!validator.qualifiedSync(33000));
  validator.onTick(50000);
  assert(!validator.qualifiedSync(50000));
  std::puts("Three-channel policy: independent MANUAL/AUTO/OFF, concurrent RMT plans, physical cap and sync loss passed.");
}
