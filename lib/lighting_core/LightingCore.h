#pragma once

#include <cstddef>
#include <cstdint>

namespace lighting {
constexpr std::size_t kChannelCount = 3;

enum class Mode : std::uint8_t {
  Off = 0,
  Manual = 1,
  Automatic = 2,
};

struct ChannelState {
  Mode mode = Mode::Off;
  std::uint8_t manualCommandPercent = 0;
  std::uint8_t relativeLightPercent = 0;
  std::uint8_t targetLightPercent = 50;
};

class LightingCore {
 public:
  bool setMode(std::size_t channel, Mode mode);
  bool setManualCommandPercent(std::size_t channel, int percent);
  bool setRelativeLightPercent(std::size_t channel, int percent);
  bool setTargetLightPercent(std::size_t channel, int percent);
  const ChannelState* getChannel(std::size_t channel) const;

 private:
  ChannelState channels_[kChannelCount]{};
};

// Aci araligi: 0..180 derece. Yarim periyot suresine esit donus degeri
// (ornegin 50 Hz icin 10000 us) tetikleme YOK demektir.
// Gercek gate zamanlamasi ve optotriyak tetiklemesi henuz uygulanmadi.
std::uint32_t angleToDelayUs(int angleDegrees, std::uint32_t frequencyHz = 50);

// Ideal direncsel yuk modeli; gercek lambanin kesin davranis tahmini degildir.
double idealLoadRms(double inputRmsVolts, int angleDegrees);
}  // namespace lighting
