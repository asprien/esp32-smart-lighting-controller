#include "ControlService.h"

#include <cstdio>

namespace lighting {

bool ControlService::apply(int channelOneBased, const ChannelCommand& command) {
  if (channelOneBased < 1 || channelOneBased > static_cast<int>(kChannelCount) ||
      (command.mode == -1 && command.manualPercent == -1 && command.targetPercent == -1) ||
      command.mode < -1 || command.mode > 2 ||
      command.manualPercent < -1 || command.manualPercent > 100 ||
      command.targetPercent < -1 || command.targetPercent > 100) return false;
  const std::size_t channel = static_cast<std::size_t>(channelOneBased - 1);
  if (command.mode >= 0) controller_.setMode(channel, static_cast<Mode>(command.mode));
  if (command.manualPercent >= 0) controller_.core().setManualCommandPercent(channel, command.manualPercent);
  if (command.targetPercent >= 0) controller_.core().setTargetLightPercent(channel, command.targetPercent);
  return true;
}

bool ControlService::statusJson(char* buffer, std::size_t capacity, bool synchronized,
                                bool physicalGateEnabled, const PhysicalGateLimit* gateLimit,
                                const PhysicalTelemetry* telemetry) const {
  if (capacity == 0) return false;
  std::size_t used = 0;
  auto append = [&](const char* format, auto... values) {
    if (used >= capacity) return false;
    const int written = std::snprintf(buffer + used, capacity - used, format, values...);
    if (written < 0 || static_cast<std::size_t>(written) >= capacity - used) return false;
    used += static_cast<std::size_t>(written);
    return true;
  };
  if (!append("%s", "{\"channels\":[")) return false;
  for (std::size_t i = 0; i < kChannelCount; ++i) {
    const auto* state = controller_.core().getChannel(i);
    const auto* out = controller_.output(i);
    const char* mode = state->mode == Mode::Off ? "off" : state->mode == Mode::Manual ? "manual" : "auto";
    const bool requested = state->mode != Mode::Off && out->rmsCommand > 0.0f && out->triggerDelayUs < 10000;
    if (!append("%s{\"id\":%u,\"mode\":\"%s\",\"manualPercent\":%u,\"targetPercent\":%u,"
                "\"ldrPercent\":%u,\"filteredPercent\":%.2f,\"rmsCommandPercent\":%.2f,"
                "\"phaseAngleDegrees\":%.2f,\"idealRmsVolts\":%.3f,\"triggerDelayUs\":%u,"
                "\"triggerRequested\":%s",
                i ? "," : "", static_cast<unsigned>(i + 1), mode,
                static_cast<unsigned>(state->manualCommandPercent),
                static_cast<unsigned>(state->targetLightPercent),
                static_cast<unsigned>(state->relativeLightPercent),
                static_cast<double>(out->filteredLight * 100.0f),
                static_cast<double>(out->rmsCommand * 100.0f),
                static_cast<double>(out->angleDegrees),
                static_cast<double>(out->rmsCommand * 24.0f), out->triggerDelayUs,
                requested ? "true" : "false")) return false;
    if (gateLimit) {
      const std::uint32_t appliedDelay = out->triggerDelayUs < gateLimit->minimumDelayUs
                                             ? gateLimit->minimumDelayUs : out->triggerDelayUs;
      const bool mayPhysicallyTrigger = state->mode == Mode::Automatic ||
          (state->mode == Mode::Manual && state->manualCommandPercent > 0);
      const bool limited = requested && mayPhysicallyTrigger &&
                           out->triggerDelayUs < gateLimit->minimumDelayUs;
      if (!append(",\"physicalMaxIdealRmsPercent\":%.2f,\"physicalAppliedDelayUs\":%u,"
                  "\"physicalLimited\":%s",
                  gateLimit->maxIdealRmsPercent, appliedDelay,
                  limited ? "true" : "false")) return false;
    }
    if (telemetry &&
        !append(",\"ldrAdcRaw\":%d,\"ldrAdcDark\":%d,\"ldrAdcBright\":%d,"
                "\"ldrCalibrated\":%s,\"actualRmsVolts\":null",
                telemetry->ldrAdcRaw[i], telemetry->ldrAdcDark[i],
                telemetry->ldrAdcBright[i], telemetry->ldrCalibrated[i] ? "true" : "false"))
      return false;
    if (!append("%s", "}")) return false;
  }
  if (telemetry)
    return append("],\"zeroCrossSynchronized\":%s,\"physicalGateEnabled\":%s,"
                  "\"actualAcZeroOffsetUs\":null}",
                  synchronized ? "true" : "false", physicalGateEnabled ? "true" : "false");
  return append("],\"zeroCrossSynchronized\":%s,\"physicalGateEnabled\":%s}",
                synchronized ? "true" : "false", physicalGateEnabled ? "true" : "false");
}

}  // namespace lighting
