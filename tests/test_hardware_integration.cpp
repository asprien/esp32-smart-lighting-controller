#include "BoardConfig.h"
#include "ControlService.h"
#include "GateScheduler.h"

#include <cassert>
#include <cstdio>
#include <cstring>

int main() {
  static_assert(!BoardConfig::kEnablePhysicalGateOutputs);
  static_assert(BoardConfig::kZeroCrossInput == 27);
  static_assert(BoardConfig::kLdrInputs[0] == 32 && BoardConfig::kLdrInputs[1] == 33 &&
                BoardConfig::kLdrInputs[2] == 34);
  static_assert(BoardConfig::kTriacGateDriverOutputs[0] == 25 &&
                BoardConfig::kTriacGateDriverOutputs[1] == 26 &&
                BoardConfig::kTriacGateDriverOutputs[2] == 23);

  lighting::FirmwareController controller;
  lighting::ControlService service(controller);
  lighting::GateScheduler gates;
  char json[2048];
  for (std::size_t i = 0; i < lighting::kChannelCount; ++i) {
    assert(controller.core().getChannel(i)->mode == lighting::Mode::Off);
    assert(!gates.gateHigh(i));
  }

  // The web status still carries three independent sensor readings with the
  // physical output permission false, including when a mode requests light.
  controller.setRelativeLight(0, 0.12f);
  controller.setRelativeLight(1, 0.51f);
  controller.setRelativeLight(2, 0.89f);
  assert(service.apply(1, {1, 50, -1}));
  controller.update(0.5f);
  assert(service.statusJson(json, sizeof(json), false, false));
  assert(std::strstr(json, "\"ldrPercent\":12"));
  assert(std::strstr(json, "\"ldrPercent\":51"));
  assert(std::strstr(json, "\"ldrPercent\":89"));
  assert(std::strstr(json, "\"physicalGateEnabled\":false"));
  assert(std::strstr(json, "\"zeroCrossSynchronized\":false"));

  gates.onZeroCross(10000, controller);
  gates.onZeroCross(20000, controller);
  assert(gates.synchronized());
  gates.cancel(0);  // OFF-like immediate cancellation of a pending pulse.
  gates.update(30000);
  assert(!gates.gateHigh(0));
  gates.update(36000);
  assert(!gates.synchronized() && !gates.gateHigh(0));
  gates.onZeroCross(40000, controller);
  assert(!gates.synchronized());
  gates.onZeroCross(50000, controller);
  assert(gates.synchronized());
  std::puts("Hardware integration regressions passed: mapping, locked status, sensor values, cancellation, sync recovery.");
}
