#pragma once

#include <cstdint>

#ifdef ARDUINO
#define ZC_INLINE __attribute__((always_inline))
#else
#define ZC_INLINE
#endif

namespace zero_cross {
inline constexpr std::uint32_t kMinPeriodUs = 8000;
inline constexpr std::uint32_t kMaxPeriodUs = 12000;
inline constexpr std::uint32_t kTimeoutUs = 15000;

struct PeriodStats {
  std::uint32_t count = 0;
  std::uint32_t last = 0;
  std::uint32_t minimum = UINT32_MAX;
  std::uint32_t maximum = 0;
  std::uint64_t total = 0;

  ZC_INLINE void add(std::uint32_t period) {
    count = count + 1;
    last = period;
    if (period < minimum) minimum = period;
    if (period > maximum) maximum = period;
    total = total + period;
  }
};

// Diagnostic-only candidate filter. Its output is never connected to gate
// scheduling. Raw and candidate timestamps are intentionally independent.
class Filter {
 public:
  ZC_INLINE void onEdge(std::uint32_t nowUs) {
    rawEdges_ = rawEdges_ + 1;
    if (rawSeen_) {
      const std::uint32_t rawPeriod = nowUs - lastRawUs_;
      rawPeriods_.add(rawPeriod);
      if (rawPeriod < kMinPeriodUs) {
        rawShortIntervals_ = rawShortIntervals_ + 1;
        lastRawShortUs_ = rawPeriod;
      } else if (rawPeriod > kMaxPeriodUs) {
        rawLongIntervals_ = rawLongIntervals_ + 1;
      }
    }
    rawSeen_ = true;
    lastRawUs_ = nowUs;

    onTick(nowUs);
    if (!candidateSeen_) {
      seed(nowUs);
      return;
    }
    const std::uint32_t period = nowUs - lastCandidateUs_;
    if (period < kMinPeriodUs) {
      rejectedShort_ = rejectedShort_ + 1;
      lastRejectedShortUs_ = period;
      noiseSinceCandidate_ = true;
      cleanStreak_ = 0;
      return;  // A short raw edge must not move the candidate timestamp.
    }
    if (period > kMaxPeriodUs) {
      gaps_ = gaps_ + 1;
      seed(nowUs);
      return;
    }
    candidatePeriods_.add(period);
    candidateEdges_ = candidateEdges_ + 1;
    lastCandidateUs_ = nowUs;
    if (candidateStreak_ < 2) candidateStreak_ = candidateStreak_ + 1;
    cleanStreak_ = noiseSinceCandidate_ ? 0 : (cleanStreak_ < 2 ? cleanStreak_ + 1 : 2);
    noiseSinceCandidate_ = false;
    timedOut_ = false;
  }

  ZC_INLINE void onTick(std::uint32_t nowUs) {
    if (candidateSeen_ && !timedOut_ && nowUs - lastCandidateUs_ > kTimeoutUs) {
      timeouts_ = timeouts_ + 1;
      timedOut_ = true;
      candidateStreak_ = 0;
      cleanStreak_ = 0;
    }
  }

  bool filteredSync(std::uint32_t nowUs) const {
    return candidateSeen_ && !timedOut_ && candidateStreak_ >= 2 &&
           nowUs - lastCandidateUs_ <= kTimeoutUs;
  }

  bool qualifiedSync(std::uint32_t nowUs) const {
    return filteredSync(nowUs) && cleanStreak_ >= 2 && !noiseSinceCandidate_;
  }

  bool rawSeen() const { return rawSeen_; }
  bool candidateSeen() const { return candidateSeen_; }
  std::uint32_t rawAge(std::uint32_t nowUs) const { return rawSeen_ ? nowUs - lastRawUs_ : 0; }
  std::uint32_t candidateAge(std::uint32_t nowUs) const {
    return candidateSeen_ ? nowUs - lastCandidateUs_ : 0;
  }
  std::uint32_t rawEdges() const { return rawEdges_; }
  std::uint32_t rawShortIntervals() const { return rawShortIntervals_; }
  std::uint32_t rawLongIntervals() const { return rawLongIntervals_; }
  std::uint32_t lastRawShortUs() const { return lastRawShortUs_; }
  std::uint32_t candidateEdges() const { return candidateEdges_; }
  std::uint32_t rejectedShort() const { return rejectedShort_; }
  std::uint32_t lastRejectedShortUs() const { return lastRejectedShortUs_; }
  std::uint32_t gaps() const { return gaps_; }
  std::uint32_t timeouts() const { return timeouts_; }
  std::uint8_t candidateStreak() const { return candidateStreak_; }
  std::uint8_t cleanStreak() const { return cleanStreak_; }
  const PeriodStats& rawPeriods() const { return rawPeriods_; }
  const PeriodStats& candidatePeriods() const { return candidatePeriods_; }

 private:
  ZC_INLINE void seed(std::uint32_t nowUs) {
    candidateSeen_ = true;
    candidateEdges_ = candidateEdges_ + 1;
    lastCandidateUs_ = nowUs;
    candidateStreak_ = 0;
    cleanStreak_ = 0;
    noiseSinceCandidate_ = false;
    timedOut_ = false;
  }

  bool rawSeen_ = false;
  bool candidateSeen_ = false;
  bool noiseSinceCandidate_ = false;
  bool timedOut_ = false;
  std::uint8_t candidateStreak_ = 0;
  std::uint8_t cleanStreak_ = 0;
  std::uint32_t lastRawUs_ = 0;
  std::uint32_t lastCandidateUs_ = 0;
  std::uint32_t rawEdges_ = 0;
  std::uint32_t rawShortIntervals_ = 0;
  std::uint32_t rawLongIntervals_ = 0;
  std::uint32_t lastRawShortUs_ = 0;
  std::uint32_t candidateEdges_ = 0;
  std::uint32_t rejectedShort_ = 0;
  std::uint32_t lastRejectedShortUs_ = 0;
  std::uint32_t gaps_ = 0;
  std::uint32_t timeouts_ = 0;
  PeriodStats rawPeriods_{};
  PeriodStats candidatePeriods_{};
};
}  // namespace zero_cross

#undef ZC_INLINE
