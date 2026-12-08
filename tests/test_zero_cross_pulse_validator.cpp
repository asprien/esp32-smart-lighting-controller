#include "BoardConfig.h"
#include "ZeroCrossPulseValidator.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>

using zero_cross::PulseValidator;

struct Rig {
  PulseValidator validator;
  std::uint32_t now = 0;
  bool high = false;

  Rig() { validator.begin(0, false); }

  void advance(std::uint32_t target) {
    assert(target >= now);
    for (;;) {
      const std::uint32_t delay = validator.nextDelayUs(now);
      if (!delay || now + delay > target) break;
      now += delay;
      validator.onTick(now, high);
    }
    now = target;
    validator.onTick(now, high);
  }

  void edge(std::uint32_t at, bool newHigh) {
    advance(at);
    high = newHigh;
    validator.onTransition(at, high);
  }

  void pulse(std::uint32_t rise, std::uint32_t width = 470) {
    edge(rise, true);
    edge(rise + width, false);
    advance(rise + width + PulseValidator::kStableLowUs);
  }
};

int main() {
  static_assert(!BoardConfig::kEnablePhysicalGateOutputs);
  static_assert(PulseValidator::kStableHighUs == 80);
  static_assert(PulseValidator::kStableLowUs == 80);

  Rig clean;
  clean.pulse(1000);
  clean.pulse(11000);
  assert(!clean.validator.qualifiedSync(clean.now));
  clean.pulse(21000);
  assert(clean.validator.qualifiedSync(clean.now));
  assert(clean.validator.references() == 3);
  assert(clean.validator.verifiedPulses() == 3);
  assert(clean.validator.highWidths().minimum == 470);
  assert(clean.validator.referencePeriods().count == 2);
  assert(clean.validator.referencePeriods().minimum == 10000);
  assert(clean.validator.validationDelays().minimum == 550);

  // 3-4 us chatter on the slow falling edge extends the measured HIGH width,
  // yet still yields exactly one reference per 10 ms half-period.
  Rig fallBounce;
  for (std::uint32_t rise : {1000U, 11000U, 21000U}) {
    fallBounce.edge(rise, true);
    fallBounce.edge(rise + 470, false);
    fallBounce.edge(rise + 473, true);
    fallBounce.edge(rise + 477, false);
    fallBounce.advance(rise + 557);
  }
  assert(fallBounce.validator.rawRises() == 6);
  assert(fallBounce.validator.rawFalls() == 6);
  assert(fallBounce.validator.fallBounces() == 3);
  assert(fallBounce.validator.references() == 3);
  assert(fallBounce.validator.referencePeriods().minimum == 10000);
  assert(fallBounce.validator.highWidths().minimum == 477);
  assert(fallBounce.validator.qualifiedSync(fallBounce.now));

  // Early HIGH chatter cannot prove a full H11AA1 pulse.
  Rig shortNoise;
  shortNoise.pulse(1000);
  shortNoise.pulse(11000);
  shortNoise.pulse(21000);
  shortNoise.edge(26000, true);
  shortNoise.edge(26004, false);
  shortNoise.advance(26084);
  assert(shortNoise.validator.rejectedHigh() == 1);
  assert(!shortNoise.validator.qualifiedSync(shortNoise.now));

  // A plausible-width extra pulse at the wrong phase is not a reference.
  Rig fake;
  fake.pulse(1000);
  fake.pulse(11000);
  fake.pulse(21000);
  fake.pulse(25000);
  assert(fake.validator.verifiedPulses() == 4);
  assert(fake.validator.references() == 3);
  assert(fake.validator.rejectedPeriod() == 1);
  assert(!fake.validator.qualifiedSync(fake.now));
  fake.pulse(31000);
  assert(!fake.validator.qualifiedSync(fake.now));
  fake.pulse(41000);
  assert(fake.validator.qualifiedSync(fake.now));

  // Continuous alternating 4 us noise never has 80 us stable HIGH/LOW.
  Rig continuous;
  continuous.pulse(1000);
  continuous.pulse(11000);
  continuous.pulse(21000);
  for (std::uint32_t at = 26000; at <= 42000; at += 4)
    continuous.edge(at, !continuous.high);
  continuous.advance(43000);
  assert(continuous.validator.rawCallbacks() > 4000);
  assert(continuous.validator.rejectedHigh() > 0);
  assert(continuous.validator.references() == 3);
  assert(!continuous.validator.qualifiedSync(continuous.now));

  // A missing half-period and AC loss both expire at 15 ms, then require
  // two new valid intervals before synchronization may return.
  Rig missing;
  missing.pulse(1000);
  missing.pulse(11000);
  missing.pulse(21000);
  missing.advance(36001);
  assert(!missing.validator.qualifiedSync(missing.now));
  assert(missing.validator.timeouts() == 1);
  missing.pulse(41000);
  assert(missing.validator.gaps() == 1);
  assert(!missing.validator.qualifiedSync(missing.now));
  missing.pulse(51000);
  assert(!missing.validator.qualifiedSync(missing.now));
  missing.pulse(61000);
  assert(missing.validator.qualifiedSync(missing.now));
  missing.advance(100000);
  assert(!missing.validator.qualifiedSync(missing.now));
  assert(missing.validator.timeouts() == 2);

  // A delayed timer check is a failed validation, never backdated proof.
  PulseValidator late;
  late.begin(0, false);
  late.onTick(80, false);
  late.onTransition(1000, true);
  late.onTick(1300, true);
  assert(late.lateChecks() == 1);
  assert(late.references() == 0);
  assert(!late.qualifiedSync(1300));

  // A duplicate GPIO callback read as the same HIGH after a real rising edge
  // discards that pulse without width/late rejection. The next good pulse
  // becomes a gap: this reproduces the field counter pattern.
  Rig duplicate;
  duplicate.pulse(1000);
  duplicate.pulse(11000);
  duplicate.pulse(21000);
  duplicate.edge(31000, true);
  duplicate.validator.onTransition(31004, true);
  duplicate.edge(31470, false);
  duplicate.advance(31550);
  duplicate.advance(36021);
  duplicate.pulse(41000);
  assert(duplicate.validator.ambiguousCallbacks() == 1);
  assert(duplicate.validator.rejectedHigh() == 0);
  assert(duplicate.validator.lateChecks() == 0);
  assert(duplicate.validator.gaps() == 1);
  assert(duplicate.validator.timeouts() == 1);
  assert(!duplicate.validator.qualifiedSync(duplicate.now));

  // The timer delay and pulse timestamp remain meaningful at micros() wrap.
  PulseValidator rollover;
  rollover.begin(0xFFFFFFD0U, false);
  assert(rollover.nextDelayUs(0xFFFFFFD0U) == 80);
  rollover.onTick(0x20U, false);
  rollover.onTransition(0x30U, true);
  assert(rollover.nextDelayUs(0x30U) == 80);
  rollover.onTick(0x80U, true);
  rollover.onTransition(0x206U, false);
  rollover.onTick(0x256U, false);
  assert(rollover.references() == 1);
  assert(rollover.highWidths().last == 470);

  std::puts("Pulse validator regressions passed: 470us width, 3-4us fall bounce, noise, fake/missing pulses, AC loss and timer lateness.");
}
