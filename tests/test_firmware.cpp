#include "BoardConfig.h"
#include "FirmwareController.h"
#include "GateScheduler.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>

using lighting::FirmwareController;
using lighting::GateScheduler;
using lighting::Mode;

void advance(FirmwareController& controller, int steps = 100) {
  for (int i = 0; i < steps; ++i) controller.update(0.01f);
}

int main() {
  FirmwareController controller;
  GateScheduler gates;
  assert(!BoardConfig::kEnablePhysicalGateOutputs);
  for (std::size_t i = 0; i < lighting::kChannelCount; ++i) {
    assert(controller.core().getChannel(i)->mode == Mode::Off);
    assert(controller.output(i)->rmsCommand == 0.0f);
  }
  gates.onZeroCross(10000, controller);
  gates.onZeroCross(20000, controller);
  assert(gates.synchronized());
  for (std::size_t i = 0; i < lighting::kChannelCount; ++i) assert(!gates.gateHigh(i));

  controller.core().setMode(0, Mode::Automatic);
  controller.core().setMode(1, Mode::Automatic);
  controller.core().setMode(2, Mode::Manual);
  controller.core().setTargetLightPercent(0, 70);
  controller.core().setTargetLightPercent(1, 70);
  controller.core().setManualCommandPercent(2, 40);
  for (std::size_t i = 0; i < lighting::kChannelCount; ++i) controller.setRelativeLight(i, 0.4f);
  advance(controller);
  const float first = controller.output(0)->rmsCommand;
  const float second = controller.output(1)->rmsCommand;
  const float third = controller.output(2)->rmsCommand;
  assert(std::fabs(first - second) < 0.001f);
  assert(std::fabs(third - 0.4f) < 0.001f);

  controller.setRelativeLight(0, 0.8f);
  advance(controller);
  assert(controller.output(0)->rmsCommand < first);
  assert(std::fabs(controller.output(1)->rmsCommand - second) < 0.002f);
  assert(std::fabs(controller.output(2)->rmsCommand - third) < 0.002f);

  controller.setRelativeLight(1, 0.1f);
  controller.setRelativeLight(2, 0.95f);
  advance(controller);
  assert(controller.output(1)->rmsCommand > second);
  assert(std::fabs(controller.output(2)->rmsCommand - third) < 0.002f);

  controller.core().setMode(1, Mode::Off);
  controller.update(0.01f);
  assert(controller.output(1)->rmsCommand == 0.0f);
  gates.onZeroCross(30000, controller);
  assert(gates.scheduledDelayUs(1) == 10000);
  gates.update(40000);
  assert(!gates.gateHigh(1));
  gates.onZeroCross(40000, controller);

  const float steady = controller.output(2)->rmsCommand;
  advance(controller, 500);
  assert(std::fabs(controller.output(2)->rmsCommand - steady) < 0.0001f);
  FirmwareController stableAuto;
  stableAuto.core().setMode(0, Mode::Automatic);
  stableAuto.core().setTargetLightPercent(0, 60);
  stableAuto.setRelativeLight(0, 0.3f);
  advance(stableAuto, 500);
  const float autoSteady = stableAuto.output(0)->rmsCommand;
  advance(stableAuto, 500);
  assert(std::fabs(stableAuto.output(0)->rmsCommand - autoSteady) < 0.0001f);
  for (std::size_t i = 0; i < lighting::kChannelCount; ++i) {
    assert(controller.output(i)->angleDegrees >= 0.0f && controller.output(i)->angleDegrees <= 180.0f);
    assert(controller.output(i)->triggerDelayUs <= 10000);
  }
  for (float command : {0.1f, 0.25f, 0.5f, 0.75f, 1.0f}) {
    const float angle = lighting::angleForRmsCommand(command);
    assert(angle >= 0.0f && angle <= 180.0f);
    assert(std::fabs(lighting::idealLoadRms(24.0, static_cast<int>(std::lround(angle))) / 24.0f - command) < 0.01f);
    assert(lighting::delayForAngle(angle) <= 10000);
  }

  gates.onZeroCross(50000, controller);
  const auto delay = gates.scheduledDelayUs(2);
  assert(delay < 10000);
  gates.update(50000 + delay);
  assert(gates.gateHigh(2));
  gates.update(50000 + delay + 100);
  assert(!gates.gateHigh(2));
  gates.update(66000);
  assert(!gates.synchronized());
  assert(!gates.gateHigh(0) && !gates.gateHigh(1) && !gates.gateHigh(2));
  gates.onZeroCross(70000, controller);
  assert(!gates.synchronized());
  gates.onZeroCross(80000, controller);
  assert(gates.synchronized());
  controller.core().setMode(0, Mode::Manual);
  controller.core().setMode(1, Mode::Manual);
  controller.core().setManualCommandPercent(0, 20);
  controller.core().setManualCommandPercent(1, 80);
  advance(controller);
  gates.onZeroCross(90000, controller);
  assert(gates.scheduledDelayUs(1) < gates.scheduledDelayUs(2));
  assert(gates.scheduledDelayUs(2) < gates.scheduledDelayUs(0));
  controller.core().setMode(0, Mode::Off);
  controller.update(0.01f);
  gates.onZeroCross(100000, controller);
  assert(gates.scheduledDelayUs(0) == 10000);
  std::puts("Firmware MOCK tests passed: isolation, modes, limits, pulses, zero-cross loss.");
}
