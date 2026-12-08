#include "BoardConfig.h"
#include "ZeroCrossFilter.h"

#include <cassert>
#include <cstdio>

using zero_cross::Filter;

int main() {
  static_assert(!BoardConfig::kEnablePhysicalGateOutputs);
  static_assert(zero_cross::kMinPeriodUs == 8000);
  static_assert(zero_cross::kMaxPeriodUs == 12000);
  static_assert(zero_cross::kTimeoutUs == 15000);

  // Clean 100 Hz requires two complete valid intervals.
  Filter clean;
  clean.onEdge(0);
  clean.onEdge(10000);
  assert(!clean.qualifiedSync(10000));
  clean.onEdge(20000);
  assert(clean.qualifiedSync(20000));
  assert(clean.candidatePeriods().count == 2);
  clean.onEdge(20004);
  assert(!clean.qualifiedSync(20004));

  // The existing 8-12 ms bounds remain inclusive, and 15 ms age is the limit.
  Filter limits;
  limits.onEdge(0);
  limits.onEdge(8000);
  limits.onEdge(20000);
  assert(limits.qualifiedSync(20000));
  assert(limits.qualifiedSync(35000));
  limits.onTick(35001);
  assert(!limits.qualifiedSync(35001));

  // 4 us and 470 us extra rising edges must not move the period baseline.
  Filter bounce;
  bounce.onEdge(0);
  bounce.onEdge(4);
  bounce.onEdge(470);
  bounce.onEdge(10000);
  bounce.onEdge(10004);
  bounce.onEdge(10470);
  bounce.onEdge(20000);
  assert(bounce.rawEdges() == 7);
  assert(bounce.rawShortIntervals() == 4);
  assert(bounce.rawPeriods().minimum == 4);
  assert(bounce.rawPeriods().maximum == 9530);
  assert(bounce.lastRawShortUs() == 466);
  assert(bounce.rejectedShort() == 4);
  assert(bounce.lastRejectedShortUs() == 470);
  assert(bounce.candidatePeriods().count == 2);
  assert(bounce.candidatePeriods().minimum == 10000);
  assert(bounce.candidatePeriods().maximum == 10000);
  assert(bounce.filteredSync(20000));
  assert(!bounce.qualifiedSync(20000));  // Contaminated periods never qualify.
  bounce.onEdge(30000);
  assert(!bounce.qualifiedSync(30000));
  bounce.onEdge(40000);
  assert(bounce.qualifiedSync(40000));

  // Continuous 4 us noise can alias into a candidate 8 ms period. The clean
  // streak guard must still deny qualified synchronization.
  Filter continuous;
  continuous.onEdge(0);
  for (std::uint32_t time = 4; time <= 40000; time += 4) continuous.onEdge(time);
  assert(continuous.rawEdges() == 10001);
  assert(continuous.rawShortIntervals() == 10000);
  assert(continuous.rejectedShort() > 9000);
  assert(!continuous.qualifiedSync(40000));

  // One missing half-cycle invalidates sync and requires two fresh periods.
  Filter missing;
  missing.onEdge(0);
  missing.onEdge(10000);
  missing.onEdge(20000);
  missing.onTick(35001);
  assert(!missing.qualifiedSync(35001));
  assert(missing.timeouts() == 1);
  missing.onEdge(40000);
  assert(missing.gaps() == 1);
  assert(missing.rawLongIntervals() == 1);
  assert(!missing.qualifiedSync(40000));
  missing.onEdge(50000);
  assert(!missing.qualifiedSync(50000));
  missing.onEdge(60000);
  assert(missing.qualifiedSync(60000));

  // AC interruption must time out once and cannot recover without new edges.
  Filter outage;
  outage.onEdge(0);
  outage.onEdge(10000);
  outage.onEdge(20000);
  outage.onTick(36000);
  outage.onTick(90000);
  assert(outage.timeouts() == 1);
  assert(!outage.filteredSync(90000));
  assert(!outage.qualifiedSync(90000));
  outage.onEdge(100000);
  outage.onEdge(110000);
  outage.onEdge(120000);
  assert(outage.qualifiedSync(120000));

  std::puts("Zero-cross filter regressions passed: 4/470 us bounce, continuous noise, missing edge, AC loss/recovery.");
}
