#include "BoardConfig.h"
#include "ControlService.h"
#include "FinalGateAccounting.h"
#include "GatePulseTiming.h"
#include "LdrCalibration.h"
#include "ThreeLampPolicy.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

int main() {
  static_assert(!BoardConfig::kEnablePhysicalGateOutputs);
  static_assert(BoardConfig::kGatePulseWidthUs == 100);
  static_assert(three_lamp::kMinPhysicalDelayUs == 3200);
  assert(three_lamp::maxIdealRmsPercent() > 90.7 &&
         three_lamp::maxIdealRmsPercent() < 90.9);

  lighting::LdrCalibration calibration;
  for (std::size_t i = 0; i < 3; ++i) {
    assert(!calibration.calibrated(i));
    assert(calibration.relative(i, 0) == 0.0f);
    assert(calibration.relative(i, 4095) == 1.0f);
  }
  assert(!calibration.set(0, 1000, 1000));
  assert(!calibration.set(0, 1000, 1099));
  assert(!calibration.set(0, -1, 4095));
  assert(!calibration.set(0, 0, 4096));
  assert(calibration.set(0, 3700, 300));  // Inverted divider polarity.
  assert(calibration.set(1, 200, 3200));
  assert(calibration.set(2, 1800, 2800));
  assert(calibration.relative(0, 3700) == 0.0f);
  assert(calibration.relative(0, 2000) == 0.5f);
  assert(calibration.relative(0, 300) == 1.0f);
  assert(calibration.relative(0, 4095) == 0.0f);
  assert(calibration.relative(1, 1700) == 0.5f);
  assert(calibration.relative(2, 2300) == 0.5f);
  assert(calibration.reset(1) && !calibration.calibrated(1));

  // Scheduled = complete + cancelled + aborted + pending. Started counts
  // completed, aborted, and a currently high pulse.
  assert(final_gate::consistent({3, 2, 1, 1, 0, true, true}));
  assert(final_gate::consistent({4, 2, 1, 2, 1, false, false}));
  assert(final_gate::consistent({1, 0, 0, 0, 0, true, false}));
  assert(!final_gate::consistent({4, 2, 1, 1, 1, false, false}));
  assert(!final_gate::consistent({1, 0, 0, 0, 0, false, true}));

  // Software timestamps bracket GPIO writes; an uncertain bound still locks
  // the session, while the alarm generation prevents an old ISR from rising.
  const auto nominal = gate_pulse::bounds(1000, 1002, 1098, 1100);
  assert(nominal.lowerUs == 96 && nominal.upperUs == 100);
  assert(!gate_pulse::mustClose(nominal, 150));
  const auto uncertain = gate_pulse::bounds(1000, 1010, 1149, 1151);
  assert(uncertain.lowerUs == 139 && uncertain.upperUs == 151);
  assert(gate_pulse::mustClose(uncertain, 150));
  assert(!gate_pulse::definitelyOver(uncertain, 150));
  const auto over = gate_pulse::bounds(1000, 1002, 1272, 1274);
  assert(gate_pulse::definitelyOver(over, 150));
  const auto wrapped = gate_pulse::bounds(0xfffffff0U, 0xfffffff2U, 0x50U, 0x52U);
  assert(wrapped.lowerUs == 94 && wrapped.upperUs == 98);
  assert(gate_pulse::alarmMatches(3200, 3200));
  assert(!gate_pulse::alarmMatches(3200, 9600));

  lighting::FirmwareController controller;
  lighting::ControlService service(controller);
  lighting::PhysicalGateLimit limit{three_lamp::kMinPhysicalDelayUs,
                                     three_lamp::maxIdealRmsPercent()};
  lighting::PhysicalTelemetry telemetry{};
  for (std::size_t i = 0; i < 3; ++i) {
    telemetry.ldrAdcRaw[i] = 2000 + static_cast<int>(i);
    telemetry.ldrAdcDark[i] = calibration.dark(i);
    telemetry.ldrAdcBright[i] = calibration.bright(i);
    telemetry.ldrCalibrated[i] = calibration.calibrated(i);
  }
  char json[2048]{};
  assert(service.statusJson(json, sizeof(json), true, false, &limit, &telemetry));
  assert(std::strstr(json, "\"ldrAdcRaw\":2000"));
  assert(std::strstr(json, "\"ldrCalibrated\":true"));
  assert(std::strstr(json, "\"ldrCalibrated\":false"));
  assert(std::strstr(json, "\"actualRmsVolts\":null"));
  assert(std::strstr(json, "\"actualAcZeroOffsetUs\":null"));
  assert(std::strstr(json, "\"physicalMaxIdealRmsPercent\":90.77"));
  assert(service.statusJson(json, sizeof(json), true, false));
  assert(!std::strstr(json, "actualRmsVolts"));

  for (auto delay : {3200U, 5500U, 9700U}) {
    assert(three_lamp::planVerifiedGate(10000, 67000, delay).result ==
           three_lamp::PlanResult::StaleReference);
  }
  std::puts("Final hardware policy: calibration polarity, accounting, unmeasured telemetry and stale gates passed.");
}
