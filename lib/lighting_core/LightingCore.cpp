#include "LightingCore.h"

#include <cmath>

namespace lighting {
namespace {
int clampPercent(int n) {
  if (n < 0) return 0;
  if (n > 100) return 100;
  return n;
}
int clampAngle(int a) {
  if (a < 0) return 0;
  if (a > 180) return 180;
  return a;
}
}  // namespace

bool LightingCore::setMode(std::size_t channel, Mode mode) {
  if (channel >= kChannelCount) return false;
  channels_[channel].mode = mode;
  return true;
}

bool LightingCore::setManualCommandPercent(std::size_t channel, int percent) {
  if (channel >= kChannelCount) return false;
  channels_[channel].manualCommandPercent = static_cast<std::uint8_t>(clampPercent(percent));
  return true;
}

bool LightingCore::setRelativeLightPercent(std::size_t channel, int percent) {
  if (channel >= kChannelCount) return false;
  channels_[channel].relativeLightPercent = static_cast<std::uint8_t>(clampPercent(percent));
  return true;
}

bool LightingCore::setTargetLightPercent(std::size_t channel, int percent) {
  if (channel >= kChannelCount) return false;
  channels_[channel].targetLightPercent = static_cast<std::uint8_t>(clampPercent(percent));
  return true;
}

const ChannelState* LightingCore::getChannel(std::size_t channel) const {
  return channel < kChannelCount ? &channels_[channel] : nullptr;
}

std::uint32_t angleToDelayUs(int angleDegrees, std::uint32_t frequencyHz) {
  if (frequencyHz == 0U) return 0U;  // Gecersiz frekans cagrilan tarafta reddedilmelidir.
  const std::uint64_t a = static_cast<std::uint64_t>(clampAngle(angleDegrees));
  const std::uint64_t denominator = 360ULL * frequencyHz;
  // En yakin mikrosaniyeye yuvarlama: aci / 360 x tam periyot.
  return static_cast<std::uint32_t>((a * 1000000ULL + denominator / 2ULL) / denominator);
}

double idealLoadRms(double inputRmsVolts, int angleDegrees) {
  if (inputRmsVolts <= 0.0) return 0.0;
  constexpr double pi = 3.14159265358979323846;
  const double alpha = clampAngle(angleDegrees) * pi / 180.0;
  double factor = 1.0 - alpha / pi + std::sin(2.0 * alpha) / (2.0 * pi);
  if (factor < 0.0) factor = 0.0;
  return inputRmsVolts * std::sqrt(factor);
}
}  // namespace lighting
