#pragma once

#include "ZeroCrossFilter.h"

#include <cstdint>

#ifdef ARDUINO
#define ZCP_INLINE __attribute__((always_inline))
#else
#define ZCP_INLINE
#endif

namespace zero_cross {

// Diagnostic only. References are timestamped at the observed RISING edge,
// but published only after a complete HIGH pulse and stable LOW have passed.
class PulseValidator {
 public:
  static constexpr std::uint32_t kStableHighUs = 80;
  static constexpr std::uint32_t kStableLowUs = 80;
  static constexpr std::uint32_t kMinHighUs = 300;
  static constexpr std::uint32_t kMaxHighUs = 700;
  static constexpr std::uint32_t kMinReferencePeriodUs = 9000;
  static constexpr std::uint32_t kMaxReferencePeriodUs = 11000;
  static constexpr std::uint32_t kMaxCheckLatenessUs = 200;

  // The initial pin level must be observed; no startup edge is inferred.
  ZCP_INLINE void begin(std::uint32_t nowUs, bool high) {
    state_ = State::AwaitLow;
    lowSinceUs_ = nowUs;
    lowKnown_ = !high;
  }

  // Returns true only for an observed level change. Duplicate GPIO callbacks
  // are counted and fail closed because their timestamp/level is ambiguous.
  ZCP_INLINE bool onTransition(std::uint32_t nowUs, bool high) {
    rawCallbacks_++;
    if (haveLevel_ && high == lastLevel_) {
      ambiguousCallbacks_++;
      invalidate();
      state_ = State::AwaitLow;
      lowKnown_ = !high;
      lowSinceUs_ = nowUs;
      return false;
    }
    haveLevel_ = true;
    lastLevel_ = high;
    if (high) {
      rawRises_++;
      if (rawRiseSeen_) rawRisePeriods_.add(nowUs - lastRawRiseUs_);
      rawRiseSeen_ = true;
      lastRawRiseUs_ = nowUs;
      if (state_ == State::Ready) {
        riseUs_ = nowUs;
        state_ = State::HighPending;
      } else if (state_ == State::LowPending) {
        fallBounces_++;
        state_ = State::HighStable;
      } else {
        // A rise before the preceding LOW was stable cannot begin a pulse.
        prematureRises_++;
        invalidate();
        state_ = State::AwaitLow;
        lowKnown_ = false;
      }
    } else {
      rawFalls_++;
      if (state_ == State::HighPending) {
        rejectHigh();
        awaitLow(nowUs);
      } else if (state_ == State::HighStable) {
        const std::uint32_t width = nowUs - riseUs_;
        if (width < kMinHighUs || width > kMaxHighUs) {
          rejectHigh();
          awaitLow(nowUs);
        } else {
          widthUs_ = width;
          lowSinceUs_ = nowUs;
          state_ = State::LowPending;
        }
      } else {
        if (state_ == State::Ready) {
          ambiguousCallbacks_++;
          invalidate();
        }
        awaitLow(nowUs);
      }
    }
    return true;
  }

  // Called at each hardware-timer deadline and in the main loop for loss of
  // signal. A late stability check is rejected, never backdated as proof.
  ZCP_INLINE void onTick(std::uint32_t nowUs, bool high) {
    if (referenceSeen_ && !timedOut_ && nowUs - lastReferenceUs_ > kTimeoutUs) {
      timeouts_++;
      timedOut_ = true;
      invalidate();
    }
    if (state_ == State::HighPending && due(nowUs, riseUs_ + kStableHighUs)) {
      if (high && !late(nowUs, riseUs_ + kStableHighUs)) {
        state_ = State::HighStable;
      } else {
        rejectHigh();
        state_ = State::AwaitLow;
        lowKnown_ = !high;
        lowSinceUs_ = nowUs;
      }
    } else if (state_ == State::HighStable &&
               due(nowUs, riseUs_ + kMaxHighUs + 1)) {
      rejectHigh();
      state_ = State::AwaitLow;
      lowKnown_ = !high;
      lowSinceUs_ = nowUs;
    } else if (state_ == State::LowPending && due(nowUs, lowSinceUs_ + kStableLowUs)) {
      if (!high && !late(nowUs, lowSinceUs_ + kStableLowUs)) {
        acceptPulse(nowUs);
        state_ = State::Ready;
      } else {
        rejectHigh();
        state_ = State::AwaitLow;
        lowKnown_ = !high;
        lowSinceUs_ = nowUs;
      }
    } else if (state_ == State::AwaitLow && lowKnown_ &&
               due(nowUs, lowSinceUs_ + kStableLowUs)) {
      if (!high && !late(nowUs, lowSinceUs_ + kStableLowUs)) {
        state_ = State::Ready;
      } else {
        if (high) ambiguousCallbacks_++;
        lowKnown_ = false;
        invalidate();
      }
    }
  }

  // Zero means no deadline. Returning a delay avoids using timestamp zero as
  // a sentinel when micros() wraps. All deadlines are within 15 ms of now.
  ZCP_INLINE std::uint32_t nextDelayUs(std::uint32_t nowUs) const {
    std::uint32_t deadline = 0;
    bool pending = false;
    switch (state_) {
      case State::AwaitLow:
        if (lowKnown_) {
          deadline = lowSinceUs_ + kStableLowUs;
          pending = true;
        }
        break;
      case State::HighPending:
        deadline = riseUs_ + kStableHighUs;
        pending = true;
        break;
      case State::HighStable:
        deadline = riseUs_ + kMaxHighUs + 1;
        pending = true;
        break;
      case State::LowPending:
        deadline = lowSinceUs_ + kStableLowUs;
        pending = true;
        break;
      case State::Ready: break;
    }
    if (referenceSeen_ && !timedOut_) {
      const std::uint32_t timeout = lastReferenceUs_ + kTimeoutUs + 1;
      if (!pending || static_cast<std::int32_t>(timeout - deadline) < 0)
        deadline = timeout;
      pending = true;
    }
    if (!pending) return 0;
    return due(nowUs, deadline) ? 1 : deadline - nowUs;
  }

  bool qualifiedSync(std::uint32_t nowUs) const {
    return referenceSeen_ && !timedOut_ && validStreak_ >= 2 &&
           nowUs - lastReferenceUs_ <= kTimeoutUs;
  }
  std::uint32_t rawCallbacks() const { return rawCallbacks_; }
  std::uint32_t rawRises() const { return rawRises_; }
  std::uint32_t rawFalls() const { return rawFalls_; }
  std::uint32_t ambiguousCallbacks() const { return ambiguousCallbacks_; }
  std::uint32_t prematureRises() const { return prematureRises_; }
  std::uint32_t fallBounces() const { return fallBounces_; }
  std::uint32_t rejectedHigh() const { return rejectedHigh_; }
  std::uint32_t rejectedPeriod() const { return rejectedPeriod_; }
  std::uint32_t gaps() const { return gaps_; }
  std::uint32_t timeouts() const { return timeouts_; }
  std::uint32_t lateChecks() const { return lateChecks_; }
  std::uint32_t verifiedPulses() const { return verifiedPulses_; }
  std::uint32_t references() const { return references_; }
  std::uint8_t validStreak() const { return validStreak_; }
  std::uint32_t referenceAge(std::uint32_t nowUs) const {
    return referenceSeen_ ? nowUs - lastReferenceUs_ : 0;
  }
  const PeriodStats& rawRisePeriods() const { return rawRisePeriods_; }
  const PeriodStats& highWidths() const { return highWidths_; }
  const PeriodStats& referencePeriods() const { return referencePeriods_; }
  const PeriodStats& validationDelays() const { return validationDelays_; }

 private:
  enum class State : std::uint8_t { AwaitLow, Ready, HighPending, HighStable, LowPending };
  ZCP_INLINE static bool due(std::uint32_t nowUs, std::uint32_t deadlineUs) {
    return static_cast<std::int32_t>(nowUs - deadlineUs) >= 0;
  }
  ZCP_INLINE bool late(std::uint32_t nowUs, std::uint32_t deadlineUs) {
    if (nowUs - deadlineUs <= kMaxCheckLatenessUs) return false;
    lateChecks_++;
    return true;
  }
  ZCP_INLINE void invalidate() { validStreak_ = 0; }
  ZCP_INLINE void rejectHigh() {
    rejectedHigh_++;
    invalidate();
  }
  ZCP_INLINE void awaitLow(std::uint32_t nowUs) {
    state_ = State::AwaitLow;
    lowKnown_ = true;
    lowSinceUs_ = nowUs;
  }
  ZCP_INLINE void acceptPulse(std::uint32_t nowUs) {
    verifiedPulses_++;
    highWidths_.add(widthUs_);
    validationDelays_.add(nowUs - riseUs_);
    if (referenceSeen_) {
      const std::uint32_t period = riseUs_ - lastReferenceUs_;
      if (period < kMinReferencePeriodUs) {
        rejectedPeriod_++;
        invalidate();
        return;  // A premature fake pulse cannot move the reference.
      }
      if (period > kMaxReferencePeriodUs) {
        gaps_++;
        invalidate();
      } else {
        referencePeriods_.add(period);
        if (validStreak_ < 2) validStreak_++;
      }
    }
    referenceSeen_ = true;
    timedOut_ = false;
    lastReferenceUs_ = riseUs_;
    references_++;
  }

  State state_ = State::AwaitLow;
  bool haveLevel_ = false;
  bool lastLevel_ = false;
  bool lowKnown_ = false;
  bool rawRiseSeen_ = false;
  bool referenceSeen_ = false;
  bool timedOut_ = false;
  std::uint8_t validStreak_ = 0;
  std::uint32_t lowSinceUs_ = 0;
  std::uint32_t riseUs_ = 0;
  std::uint32_t widthUs_ = 0;
  std::uint32_t lastRawRiseUs_ = 0;
  std::uint32_t lastReferenceUs_ = 0;
  std::uint32_t rawCallbacks_ = 0;
  std::uint32_t rawRises_ = 0;
  std::uint32_t rawFalls_ = 0;
  std::uint32_t ambiguousCallbacks_ = 0;
  std::uint32_t prematureRises_ = 0;
  std::uint32_t fallBounces_ = 0;
  std::uint32_t rejectedHigh_ = 0;
  std::uint32_t rejectedPeriod_ = 0;
  std::uint32_t gaps_ = 0;
  std::uint32_t timeouts_ = 0;
  std::uint32_t lateChecks_ = 0;
  std::uint32_t verifiedPulses_ = 0;
  std::uint32_t references_ = 0;
  PeriodStats rawRisePeriods_{};
  PeriodStats highWidths_{};
  PeriodStats referencePeriods_{};
  PeriodStats validationDelays_{};
};
}  // namespace zero_cross

#undef ZCP_INLINE
