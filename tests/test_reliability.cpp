#include "BoardConfig.h"
#include "ControlService.h"
#include "GateScheduler.h"
#include "MockSensors.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace lighting;

static void settle(FirmwareController& controller, int steps = 120) {
  for (int i = 0; i < steps; ++i) controller.update(0.01f);
}

static void report(const char* name) { std::printf("PASS %s\n", name); }

int main() {
  FirmwareController controller;
  ControlService service(controller);
  GateScheduler gates;
  assert(!BoardConfig::kEnablePhysicalGateOutputs);
  for (std::size_t i = 0; i < kChannelCount; ++i) {
    assert(controller.core().getChannel(i)->mode == Mode::Off);
    assert(controller.output(i)->rmsCommand == 0);
  }
  report("safe_start");

  for (std::size_t i = 0; i < kChannelCount; ++i) {
    const float first = mockRelativeLight(i, 0.0f);
    const float later = mockRelativeLight(i, 1.0f);
    assert(first >= 0.0f && first <= 1.0f);
    assert(later >= 0.0f && later <= 1.0f);
    assert(std::fabs(later - first) > 0.001f);
  }
  report("mock_sensor_signals");

  assert(service.apply(1, {1, 50, -1}));
  assert(service.apply(2, {1, 100, -1}));
  settle(controller);
  assert(std::fabs(controller.output(0)->rmsCommand * 24 - 12) < 0.01);
  assert(std::fabs(controller.output(1)->rmsCommand * 24 - 24) < 0.01);
  assert(std::fabs(idealLoadRms(24, static_cast<int>(std::lround(controller.output(0)->angleDegrees))) - 12) < 0.1);
  report("manual_rms_50_100");

  assert(service.apply(3, {2, -1, 80}));
  controller.setRelativeLight(2, 0.1f);
  settle(controller);
  const float lowLightCommand = controller.output(2)->rmsCommand;
  controller.setRelativeLight(2, 0.9f);
  settle(controller);
  assert(controller.output(2)->rmsCommand < lowLightCommand - 0.3f);
  assert(controller.output(0)->rmsCommand == 0.5f && controller.output(1)->rmsCommand == 1.0f);
  report("auto_response_and_isolation");

  assert(service.apply(1, {2, -1, 70}));
  controller.setRelativeLight(0, 0.2f);
  settle(controller);
  assert(controller.output(0)->rmsCommand > 0.5f);
  assert(service.apply(1, {0, -1, -1}));
  assert(controller.output(0)->rmsCommand == 0);
  assert(controller.output(0)->triggerDelayUs == 10000);
  assert(!service.apply(0, {1, 50, -1}));
  assert(!service.apply(4, {1, 50, -1}));
  assert(!service.apply(1, {3, -1, -1}));
  assert(!service.apply(1, {-1, 101, -1}));
  assert(controller.core().getChannel(0)->mode == Mode::Off);
  report("transitions_and_invalid_commands");

  controller.setRelativeLight(2, -2.0f);
  assert(controller.core().getChannel(2)->relativeLightPercent == 0);
  controller.setRelativeLight(2, 2.0f);
  assert(controller.core().getChannel(2)->relativeLightPercent == 100);
  controller.setRelativeLight(2, 0.3f);
  settle(controller, 500);
  const float steady = controller.output(2)->rmsCommand;
  settle(controller, 500);
  assert(std::fabs(controller.output(2)->rmsCommand - steady) < 0.001f);
  for (int i = 0; i < 100; ++i) {
    assert(service.apply(1, {i % 3, i % 101, i % 101}));
    controller.update(0.01f);
    const auto* out = controller.output(0);
    assert(out->angleDegrees >= 0 && out->angleDegrees <= 180);
    assert(out->triggerDelayUs <= 10000);
  }
  report("sensor_limits_stability_fast_modes");

  assert(service.apply(1, {0, -1, -1}));
  assert(service.apply(2, {1, 100, -1}));
  assert(service.apply(3, {1, 50, -1}));
  settle(controller);
  gates.onZeroCross(10000, controller);
  gates.onZeroCross(20000, controller);
  assert(gates.synchronized());
  assert(gates.scheduledDelayUs(0) == 10000);
  assert(gates.scheduledDelayUs(1) == 0);
  assert(gates.scheduledDelayUs(2) > 0 && gates.scheduledDelayUs(2) < 10000);
  gates.update(20000);
  assert(!gates.gateHigh(0) && gates.gateHigh(1) && !gates.gateHigh(2));
  gates.update(20000 + gates.scheduledDelayUs(2));
  assert(gates.gateHigh(2));
  gates.update(40000);
  assert(!gates.synchronized() && !gates.gateHigh(0) && !gates.gateHigh(1) && !gates.gateHigh(2));
  gates.onZeroCross(50000, controller);
  assert(!gates.synchronized());
  gates.onZeroCross(60000, controller);
  assert(gates.synchronized() && gates.scheduledDelayUs(0) == 10000);
  report("gate_isolation_off_cross_loss_recovery");

  char json[2048];
  assert(service.statusJson(json, sizeof(json), gates.synchronized(), false));
  assert(!service.statusJson(json, 4, false, false));
  report("status_contract_and_buffer_limit");
}
