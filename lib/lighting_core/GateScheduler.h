#pragma once

#include "FirmwareController.h"

#include <cstddef>
#include <cstdint>

namespace lighting {

struct GateSettings {
  std::uint32_t halfCycleUs = 10000;
  std::uint32_t pulseWidthUs = 100;
  std::uint32_t minCrossIntervalUs = 8000;
  std::uint32_t maxCrossIntervalUs = 12000;
  std::uint32_t crossTimeoutUs = 15000;
};

// Portable, deterministic event scheduler for virtual inputs and unit tests.
// The ESP32 hardware adapter uses the same timing plan with three hardware timers.
class GateScheduler {
 public:
  explicit GateScheduler(GateSettings settings = {}) : settings_(settings) {}
  void onZeroCross(std::uint32_t nowUs, const FirmwareController& controller);
  void update(std::uint32_t nowUs);
  void cancel(std::size_t channel);
  bool gateHigh(std::size_t channel) const;
  bool synchronized() const { return synchronized_; }
  std::uint32_t scheduledDelayUs(std::size_t channel) const;

 private:
  GateSettings settings_{};
  std::uint32_t lastCrossUs_ = 0;
  std::uint32_t fireAtUs_[kChannelCount]{};
  std::uint32_t offAtUs_[kChannelCount]{};
  std::uint32_t delays_[kChannelCount]{};
  bool seenCross_ = false;
  bool synchronized_ = false;
  bool armed_[kChannelCount]{};
  bool high_[kChannelCount]{};
};

}  // namespace lighting
