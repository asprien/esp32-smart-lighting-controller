#pragma once

#include "LightingCore.h"

#include <cstddef>
#include <cstdint>

namespace lighting {

struct ControlSettings {
  float filterTimeSeconds = 0.04f;
  float deadband = 0.005f;
  float autoGain = 2.0f;
  float commandRatePerSecond = 1.0f;
  std::uint32_t frequencyHz = 50;
};

struct ChannelOutput {
  float filteredLight = 0.0f;
  float rmsCommand = 0.0f;
  float angleDegrees = 180.0f;
  std::uint32_t triggerDelayUs = 10000;
  float idealPowerWatts = 0.0f;
};

class FirmwareController {
 public:
  explicit FirmwareController(ControlSettings settings = {}) : settings_(settings) {}
  LightingCore& core() { return core_; }
  const LightingCore& core() const { return core_; }
  bool setMode(std::size_t channel, Mode mode);
  void setRelativeLight(std::size_t channel, float light);
  void update(float elapsedSeconds);
  const ChannelOutput* output(std::size_t channel) const;

 private:
  LightingCore core_{};
  ControlSettings settings_{};
  float measuredLight_[kChannelCount]{};
  ChannelOutput outputs_[kChannelCount]{};
};

float angleForRmsCommand(float command);
std::uint32_t delayForAngle(float angleDegrees, std::uint32_t frequencyHz = 50);

}  // namespace lighting
