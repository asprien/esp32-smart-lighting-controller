#include "BoardConfig.h"
#include "ZeroCrossRmtValidator.h"

#include <cassert>
#include <cstdio>

using zero_cross::RmtSegment;
using zero_cross::RmtValidator;

static constexpr RmtSegment kClean[] = {{470, true}, {1500, false}};

void pulse(RmtValidator& validator, std::uint32_t riseUs,
           const RmtSegment* segments = kClean, std::size_t count = 2) {
  validator.onFrame(riseUs + 470 + 1500 + 20, segments, count, true, true);
}

int main() {
  static_assert(!BoardConfig::kEnablePhysicalGateOutputs);
  static_assert(RmtValidator::kGlitchFilterUs == 3);
  static_assert(RmtValidator::kIdleUs == 1500);

  RmtValidator clean;
  pulse(clean, 1000);
  pulse(clean, 11000);
  assert(!clean.qualifiedSync(12990));
  pulse(clean, 21000);
  assert(clean.qualifiedSync(22990));
  assert(clean.references() == 3);
  assert(clean.lastRiseEstimateUs() == 21020);
  assert(clean.widths().minimum == 470);
  assert(clean.periods().minimum == 10000);
  assert(clean.periods().maximum == 10000);

  // ESP32 may return only the HIGH duration followed by a zero-period EOF.
  RmtValidator eof;
  constexpr RmtSegment kHighOnly[] = {{470, true}};
  pulse(eof, 1000, kHighOnly, 1);
  pulse(eof, 11000, kHighOnly, 1);
  pulse(eof, 21000, kHighOnly, 1);
  assert(eof.qualifiedSync(22990));
  assert(eof.trailingLows().count == 0);

  // The ESP32 RMT filter cannot guarantee removal of 4 us chatter. Extra
  // captured segments fail the frame-shape check and drop synchronization.
  RmtValidator chatter;
  pulse(chatter, 1000);
  pulse(chatter, 11000);
  pulse(chatter, 21000);
  constexpr RmtSegment kExtra[] = {
      {470, true}, {4, false}, {4, true}, {1500, false}};
  pulse(chatter, 31000, kExtra, 4);
  assert(chatter.malformed() == 1);
  assert(!chatter.qualifiedSync(32990));

  RmtValidator fake;
  pulse(fake, 1000);
  pulse(fake, 11000);
  pulse(fake, 21000);
  pulse(fake, 25000);
  assert(fake.early() == 1);
  assert(fake.references() == 3);
  assert(!fake.qualifiedSync(26990));
  pulse(fake, 31000);
  assert(!fake.qualifiedSync(32990));
  pulse(fake, 41000);
  assert(fake.qualifiedSync(42990));

  RmtValidator missing;
  pulse(missing, 1000);
  pulse(missing, 11000);
  pulse(missing, 21000);
  missing.onTick(36021);
  assert(missing.timeouts() == 1);
  assert(!missing.qualifiedSync(36021));
  pulse(missing, 41000);
  assert(missing.gaps() == 1);
  pulse(missing, 51000);
  assert(!missing.qualifiedSync(52990));
  pulse(missing, 61000);
  assert(missing.qualifiedSync(62990));
  missing.onTick(100000);
  assert(!missing.qualifiedSync(100000));
  assert(missing.timeouts() == 2);

  RmtValidator invalid;
  constexpr RmtSegment kTooNarrow[] = {{4, true}, {1500, false}};
  pulse(invalid, 1000, kTooNarrow);
  assert(invalid.widthRejects() == 1);
  constexpr RmtSegment kStuckHigh[] = {{1600, true}};
  invalid.onFrame(11000 + 1600, kStuckHigh, 1, true, false);
  assert(invalid.malformed() == 1);
  constexpr RmtSegment kNoIdle[] = {{470, true}, {4, false}};
  pulse(invalid, 21000, kNoIdle);
  assert(invalid.malformed() == 2);
  assert(invalid.references() == 0);

  RmtValidator loss;
  pulse(loss, 1000);
  pulse(loss, 11000);
  pulse(loss, 21000);
  loss.onCaptureFault();  // Queue overflow or RMT rearm failure.
  assert(loss.fault());
  assert(!loss.qualifiedSync(22990));
  pulse(loss, 31000);
  pulse(loss, 41000);
  assert(!loss.qualifiedSync(42990));  // Fault remains latched.

  std::puts("RMT validator regressions passed: clean width/period, chatter, fake/missing pulse, AC loss and capture fault.");
}
