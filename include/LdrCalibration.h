#pragma once

#include <cstddef>
#include <cstdint>

namespace lighting {

// ADC endpoints are raw counts, not lux. Either divider polarity is valid.
class LdrCalibration {
 public:
  static constexpr std::size_t kChannels = 3;
  static constexpr int kAdcMax = 4095;
  static constexpr int kMinSpan = 100;

  LdrCalibration() = default;

  bool set(std::size_t channel, int dark, int bright) {
    if (channel >= kChannels || dark < 0 || dark > kAdcMax ||
        bright < 0 || bright > kAdcMax ||
        (bright > dark ? bright - dark : dark - bright) < kMinSpan) return false;
    dark_[channel] = dark;
    bright_[channel] = bright;
    calibrated_[channel] = true;
    return true;
  }

  bool reset(std::size_t channel) {
    if (channel >= kChannels) return false;
    dark_[channel] = 0;
    bright_[channel] = kAdcMax;
    calibrated_[channel] = false;
    return true;
  }

  float relative(std::size_t channel, int raw) const {
    if (channel >= kChannels) return 0.0f;
    const int span = bright_[channel] - dark_[channel];
    const float fraction = static_cast<float>(raw - dark_[channel]) / span;
    return fraction < 0.0f ? 0.0f : fraction > 1.0f ? 1.0f : fraction;
  }

  int dark(std::size_t channel) const { return dark_[channel]; }
  int bright(std::size_t channel) const { return bright_[channel]; }
  bool calibrated(std::size_t channel) const { return calibrated_[channel]; }

 private:
  int dark_[kChannels]{};
  int bright_[kChannels]{kAdcMax, kAdcMax, kAdcMax};
  bool calibrated_[kChannels]{};
};

}  // namespace lighting
