#pragma once

#include "ZeroCrossFilter.h"

#include <cstddef>
#include <cstdint>

namespace zero_cross {

struct RmtSegment {
  std::uint16_t durationUs = 0;
  bool high = false;
};

// RMT measures HIGH width; completion after idle plus a terminal LOW sample
// rejects a stuck HIGH. No GPIO CHANGE ISR is involved.
class RmtValidator {
 public:
  static constexpr std::uint32_t kIdleUs = 1500;
  // Original ESP32 RX filter counts 80 MHz APB ticks (max 255 = 3.1875 us).
  // At 3 us it cannot promise removal of the observed 4 us chatter.
  static constexpr std::uint32_t kGlitchFilterUs = 3;
  static constexpr std::uint32_t kMinHighUs = 300;
  static constexpr std::uint32_t kMaxHighUs = 700;
  static constexpr std::uint32_t kMinPeriodUs = 9000;
  static constexpr std::uint32_t kMaxPeriodUs = 11000;

  // doneUs is captured in the RMT RX done ISR. The estimated rising instant
  // subtracts HIGH width and configured idle time. ISR latency and AC-zero
  // offset remain unknown; consumers must reject deadlines already passed.
  void onFrame(std::uint32_t doneUs, const RmtSegment* segments,
               std::size_t count, bool lastFrame, bool terminalLow) {
    frames_++;
    segments_ += static_cast<std::uint32_t>(count);
    if (fault_) return;
    if (!lastFrame || !terminalLow || !segments || count < 1 || count > 16) {
      malformed_++;
      invalidate();
      return;
    }

    std::size_t highIndex = count;
    std::uint32_t highCount = 0;
    for (std::size_t i = 0; i < count; ++i) {
      if (!segments[i].durationUs) {
        malformed_++;
        invalidate();
        return;
      }
      if (segments[i].high) {
        highIndex = i;
        highCount++;
      }
    }
    // The final LOW interval may be represented only by a zero-duration EOF
    // marker, so it need not appear in the returned symbols. The RMT idle
    // event and a terminal LOW sample jointly prove its polarity/duration.
    // One optional captured LOW segment may follow the sole HIGH segment.
    const bool hasTrailingLow = highIndex + 2 == count && !segments[count - 1].high;
    if (highCount != 1 ||
        !(highIndex + 1 == count || hasTrailingLow) ||
        (hasTrailingLow && segments[count - 1].durationUs < 80)) {
      malformed_++;
      invalidate();
      return;
    }
    const std::uint32_t width = segments[highIndex].durationUs;
    if (width < kMinHighUs || width > kMaxHighUs) {
      widthRejects_++;
      invalidate();
      return;
    }

    shapeVerified_++;
    widths_.add(width);
    if (hasTrailingLow) trailingLows_.add(segments[count - 1].durationUs);
    const std::uint32_t riseEstimate = doneUs - width - kIdleUs;
    if (referenceSeen_) {
      const std::uint32_t period = riseEstimate - lastRiseEstimateUs_;
      if (period < kMinPeriodUs) {
        early_++;
        invalidate();
        return;  // A premature complete pulse does not move the baseline.
      }
      if (period > kMaxPeriodUs) {
        gaps_++;
        invalidate();
      } else {
        periods_.add(period);
        if (validStreak_ < 2) validStreak_++;
      }
    }
    referenceSeen_ = true;
    timedOut_ = false;
    lastRiseEstimateUs_ = riseEstimate;
    references_++;
  }

  void onTick(std::uint32_t nowUs) {
    if (referenceSeen_ && !timedOut_ && nowUs - lastRiseEstimateUs_ > kTimeoutUs) {
      timedOut_ = true;
      timeouts_++;
      invalidate();
    }
  }

  void onCaptureFault() {
    captureFaults_++;
    fault_ = true;  // A queue loss or failed rearm needs a fresh firmware start.
    invalidate();
  }

  bool qualifiedSync(std::uint32_t nowUs) const {
    return !fault_ && referenceSeen_ && !timedOut_ && validStreak_ >= 2 &&
           nowUs - lastRiseEstimateUs_ <= kTimeoutUs;
  }
  bool fault() const { return fault_; }
  std::uint32_t frames() const { return frames_; }
  std::uint32_t segments() const { return segments_; }
  std::uint32_t malformed() const { return malformed_; }
  std::uint32_t widthRejects() const { return widthRejects_; }
  std::uint32_t shapeVerified() const { return shapeVerified_; }
  std::uint32_t references() const { return references_; }
  std::uint32_t early() const { return early_; }
  std::uint32_t gaps() const { return gaps_; }
  std::uint32_t timeouts() const { return timeouts_; }
  std::uint32_t captureFaults() const { return captureFaults_; }
  std::uint8_t validStreak() const { return validStreak_; }
  std::uint32_t referenceAge(std::uint32_t nowUs) const {
    return referenceSeen_ ? nowUs - lastRiseEstimateUs_ : 0;
  }
  std::uint32_t lastRiseEstimateUs() const { return lastRiseEstimateUs_; }
  const PeriodStats& widths() const { return widths_; }
  const PeriodStats& trailingLows() const { return trailingLows_; }
  const PeriodStats& periods() const { return periods_; }

 private:
  void invalidate() { validStreak_ = 0; }

  bool referenceSeen_ = false;
  bool timedOut_ = false;
  bool fault_ = false;
  std::uint8_t validStreak_ = 0;
  std::uint32_t lastRiseEstimateUs_ = 0;
  std::uint32_t frames_ = 0;
  std::uint32_t segments_ = 0;
  std::uint32_t malformed_ = 0;
  std::uint32_t widthRejects_ = 0;
  std::uint32_t shapeVerified_ = 0;
  std::uint32_t references_ = 0;
  std::uint32_t early_ = 0;
  std::uint32_t gaps_ = 0;
  std::uint32_t timeouts_ = 0;
  std::uint32_t captureFaults_ = 0;
  PeriodStats widths_{};
  PeriodStats trailingLows_{};
  PeriodStats periods_{};
};

}  // namespace zero_cross
