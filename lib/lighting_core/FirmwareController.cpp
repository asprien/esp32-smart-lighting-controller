#include "FirmwareController.h"

#include <cmath>

namespace lighting {
namespace {
float clamp(float value, float low, float high) {
  if (value < low) return low;
  if (value > high) return high;
  return value;
}
}  // namespace

float angleForRmsCommand(float command) {
  command = clamp(command, 0.0f, 1.0f);
  if (command <= 0.0f) return 180.0f;
  if (command >= 1.0f) return 0.0f;
  float low = 0.0f;
  float high = 180.0f;
  constexpr double pi = 3.14159265358979323846;
  for (int i = 0; i < 17; ++i) {
    const float mid = (low + high) * 0.5f;
    const double alpha = mid * pi / 180.0;
    const double rmsFraction = std::sqrt(1.0 - alpha / pi + std::sin(2.0 * alpha) / (2.0 * pi));
    if (rmsFraction > command) {
      low = mid;
    } else {
      high = mid;
    }
  }
  return (low + high) * 0.5f;
}

std::uint32_t delayForAngle(float angleDegrees, std::uint32_t frequencyHz) {
  if (frequencyHz == 0) return 0;
  const double bounded = clamp(angleDegrees, 0.0f, 180.0f);
  return static_cast<std::uint32_t>(std::lround(bounded * 1000000.0 / (360.0 * frequencyHz)));
}

bool FirmwareController::setMode(std::size_t channel, Mode mode) {
  if (!core_.setMode(channel, mode)) return false;
  if (mode == Mode::Off) {
    outputs_[channel].rmsCommand = 0.0f;
    outputs_[channel].angleDegrees = 180.0f;
    outputs_[channel].triggerDelayUs = delayForAngle(180.0f, settings_.frequencyHz);
    outputs_[channel].idealPowerWatts = 0.0f;
  }
  return true;
}

void FirmwareController::setRelativeLight(std::size_t channel, float light) {
  if (channel >= kChannelCount) return;
  measuredLight_[channel] = clamp(light, 0.0f, 1.0f);
  core_.setRelativeLightPercent(channel, static_cast<int>(std::lround(measuredLight_[channel] * 100.0f)));
}

void FirmwareController::update(float elapsedSeconds) {
  if (elapsedSeconds <= 0.0f) return;
  const float filterWeight = elapsedSeconds / (settings_.filterTimeSeconds + elapsedSeconds);
  const float maxStep = settings_.commandRatePerSecond * elapsedSeconds;
  for (std::size_t i = 0; i < kChannelCount; ++i) {
    ChannelOutput& out = outputs_[i];
    const ChannelState* state = core_.getChannel(i);
    out.filteredLight += filterWeight * (measuredLight_[i] - out.filteredLight);
    float desired = 0.0f;
    if (state->mode == Mode::Manual) {
      desired = state->manualCommandPercent / 100.0f;
    } else if (state->mode == Mode::Automatic) {
      const float error = state->targetLightPercent / 100.0f - out.filteredLight;
      const float deadzone = error > settings_.deadband ? error - settings_.deadband
                             : error < -settings_.deadband ? error + settings_.deadband : 0.0f;
      desired = clamp(settings_.autoGain * deadzone, 0.0f, 1.0f);
    }
    if (state->mode == Mode::Off) {
      out.rmsCommand = 0.0f;
    } else {
      out.rmsCommand += clamp(desired - out.rmsCommand, -maxStep, maxStep);
      out.rmsCommand = clamp(out.rmsCommand, 0.0f, 1.0f);
    }
    out.angleDegrees = angleForRmsCommand(out.rmsCommand);
    out.triggerDelayUs = delayForAngle(out.angleDegrees, settings_.frequencyHz);
    out.idealPowerWatts = 10.0f * out.rmsCommand * out.rmsCommand;
  }
}

const ChannelOutput* FirmwareController::output(std::size_t channel) const {
  return channel < kChannelCount ? &outputs_[channel] : nullptr;
}

}  // namespace lighting
