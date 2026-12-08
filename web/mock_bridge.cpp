#include "ControlService.h"
#include "GateScheduler.h"
#include "MockSensors.h"

#include <cstddef>
#include <cstdint>
#include <new>

namespace {
struct MockContext {
  lighting::FirmwareController controller;
  lighting::ControlService service{controller};
  lighting::GateScheduler gates;
  std::uint32_t nowUs = 0;
  float ldr[lighting::kChannelCount]{};
  bool overrideLdr[lighting::kChannelCount]{};
};
}  // namespace

extern "C" {
void* mockCreate() { return new (std::nothrow) MockContext; }
void mockDestroy(void* pointer) { delete static_cast<MockContext*>(pointer); }

bool mockApply(void* pointer, int channel, int mode, int manual, int target) {
  if (!pointer) return false;
  auto* context = static_cast<MockContext*>(pointer);
  const bool applied = context->service.apply(channel, {mode, manual, target});
  if (applied && mode == static_cast<int>(lighting::Mode::Off)) context->gates.cancel(channel - 1);
  return applied;
}

bool mockSetLdr(void* pointer, int channel, int percent) {
  if (!pointer || channel < 1 || channel > 3 || percent < 0 || percent > 100) return false;
  auto* context = static_cast<MockContext*>(pointer);
  context->ldr[channel - 1] = percent / 100.0f;
  context->overrideLdr[channel - 1] = true;
  return true;
}

void mockStep(void* pointer) {
  if (!pointer) return;
  auto* context = static_cast<MockContext*>(pointer);
  context->nowUs += 10000;
  const float seconds = context->nowUs / 1000000.0f;
  for (std::size_t i = 0; i < lighting::kChannelCount; ++i) {
    if (!context->overrideLdr[i]) {
      context->ldr[i] = lighting::mockRelativeLight(i, seconds);
    }
    context->controller.setRelativeLight(i, context->ldr[i]);
  }
  context->controller.update(0.01f);
  context->gates.onZeroCross(context->nowUs, context->controller);
  context->gates.update(context->nowUs);
}

bool mockStatus(void* pointer, char* buffer, std::size_t capacity) {
  if (!pointer || !buffer) return false;
  auto* context = static_cast<MockContext*>(pointer);
  return context->service.statusJson(buffer, capacity, context->gates.synchronized(), false);
}
}
