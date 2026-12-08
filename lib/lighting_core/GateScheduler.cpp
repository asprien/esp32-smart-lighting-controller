#include "GateScheduler.h"

namespace lighting {

void GateScheduler::onZeroCross(std::uint32_t nowUs, const FirmwareController& controller) {
  const std::uint32_t interval = nowUs - lastCrossUs_;
  const bool valid = seenCross_ && interval >= settings_.minCrossIntervalUs &&
                     interval <= settings_.maxCrossIntervalUs;
  if (seenCross_ && interval < settings_.minCrossIntervalUs) return;
  seenCross_ = true;
  lastCrossUs_ = nowUs;
  synchronized_ = valid;
  for (std::size_t i = 0; i < kChannelCount; ++i) {
    high_[i] = false;
    armed_[i] = false;
    delays_[i] = settings_.halfCycleUs;
    const ChannelOutput* output = controller.output(i);
    if (!valid || controller.core().getChannel(i)->mode == Mode::Off ||
        output->rmsCommand <= 0.0f || output->triggerDelayUs >= settings_.halfCycleUs ||
        output->triggerDelayUs + settings_.pulseWidthUs >= settings_.halfCycleUs) continue;
    delays_[i] = output->triggerDelayUs;
    fireAtUs_[i] = nowUs + delays_[i];
    offAtUs_[i] = fireAtUs_[i] + settings_.pulseWidthUs;
    armed_[i] = true;
  }
}

void GateScheduler::update(std::uint32_t nowUs) {
  if (!seenCross_ || nowUs - lastCrossUs_ > settings_.crossTimeoutUs) {
    synchronized_ = false;
    for (std::size_t i = 0; i < kChannelCount; ++i) {
      armed_[i] = false;
      high_[i] = false;
    }
    return;
  }
  for (std::size_t i = 0; i < kChannelCount; ++i) {
    if (!armed_[i]) continue;
    if (static_cast<std::int32_t>(nowUs - offAtUs_[i]) >= 0) {
      high_[i] = false;
      armed_[i] = false;
    } else if (static_cast<std::int32_t>(nowUs - fireAtUs_[i]) >= 0) {
      high_[i] = true;
    }
  }
}

bool GateScheduler::gateHigh(std::size_t channel) const {
  return channel < kChannelCount && high_[channel];
}

void GateScheduler::cancel(std::size_t channel) {
  if (channel >= kChannelCount) return;
  armed_[channel] = false;
  high_[channel] = false;
  delays_[channel] = settings_.halfCycleUs;
}

std::uint32_t GateScheduler::scheduledDelayUs(std::size_t channel) const {
  return channel < kChannelCount ? delays_[channel] : settings_.halfCycleUs;
}

}  // namespace lighting
