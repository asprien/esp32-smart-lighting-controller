#include "BoardConfig.h"
#include "ZeroCrossFilter.h"
#include "ZeroCrossPulseValidator.h"

#include <Arduino.h>
#include <cstring>
#include <driver/gpio.h>

static_assert(!BoardConfig::kEnablePhysicalGateOutputs,
              "Zero-cross diagnostic must keep the main physical gate lock closed");
static_assert(BoardConfig::kZeroCrossInput == 27);
static_assert(BoardConfig::kTriacGateDriverOutputs[0] == 25 &&
              BoardConfig::kTriacGateDriverOutputs[1] == 26 &&
              BoardConfig::kTriacGateDriverOutputs[2] == 23);

namespace {
portMUX_TYPE crossMux = portMUX_INITIALIZER_UNLOCKED;
zero_cross::Filter filter;
zero_cross::PulseValidator pulse;
hw_timer_t* validationTimer = nullptr;
bool validationTimerReady = false;
char command[24]{};
std::size_t commandLength = 0;

// Caller holds crossMux; the timer is never used for physical gate output.
void IRAM_ATTR armValidationTimer(std::uint32_t nowUs) {
  if (!validationTimer) return;
  timerStop(validationTimer);
  const std::uint32_t delayUs = pulse.nextDelayUs(nowUs);
  if (delayUs) {
    timerWrite(validationTimer, 0);
    timerAlarm(validationTimer, delayUs, false, 0);
    timerStart(validationTimer);
  }
}

void IRAM_ATTR validationTimerIsr() {
  const std::uint32_t nowUs = micros();
  const bool high = gpio_get_level(static_cast<gpio_num_t>(BoardConfig::kZeroCrossInput)) != 0;
  portENTER_CRITICAL_ISR(&crossMux);
  pulse.onTick(nowUs, high);
  filter.onTick(nowUs);
  armValidationTimer(nowUs);
  portEXIT_CRITICAL_ISR(&crossMux);
}

void IRAM_ATTR zeroCrossIsr() {
  const std::uint32_t nowUs = micros();
  const bool high = gpio_get_level(static_cast<gpio_num_t>(BoardConfig::kZeroCrossInput)) != 0;
  portENTER_CRITICAL_ISR(&crossMux);
  if (pulse.onTransition(nowUs, high) && high) filter.onEdge(nowUs);
  armValidationTimer(nowUs);
  portEXIT_CRITICAL_ISR(&crossMux);
}

void holdGatesLow() {
  for (int pin : BoardConfig::kTriacGateDriverOutputs) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
}

void printPeriods(const char* label, const zero_cross::PeriodStats& stats) {
  Serial.printf("%s n=%lu", label, static_cast<unsigned long>(stats.count));
  if (stats.count) {
    Serial.printf(" last=%lu min=%lu avg=%.1f max=%lu us",
                  static_cast<unsigned long>(stats.last),
                  static_cast<unsigned long>(stats.minimum),
                  static_cast<double>(stats.total) / stats.count,
                  static_cast<unsigned long>(stats.maximum));
  }
  Serial.println();
}

void printStatus() {
  zero_cross::Filter snapshot;
  zero_cross::PulseValidator pulseSnapshot;
  std::uint32_t nowUs;
  portENTER_CRITICAL(&crossMux);
  nowUs = micros();
  filter.onTick(nowUs);
  snapshot = filter;
  pulseSnapshot = pulse;
  portEXIT_CRITICAL(&crossMux);
  Serial.printf("ZERO CROSS DIAGNOSTIC: GPIO27 CHANGE + 1MHz stability timer=%s; gate permission LOCKED; GPIO25/26/23 LOW\n",
                validationTimerReady ? "ready" : "FAULT");
  Serial.printf("PULSE RAW callbacks=%lu rises=%lu falls=%lu ambiguous=%lu premature_rises=%lu fall_bounces=%lu\n",
                static_cast<unsigned long>(pulseSnapshot.rawCallbacks()),
                static_cast<unsigned long>(pulseSnapshot.rawRises()),
                static_cast<unsigned long>(pulseSnapshot.rawFalls()),
                static_cast<unsigned long>(pulseSnapshot.ambiguousCallbacks()),
                static_cast<unsigned long>(pulseSnapshot.prematureRises()),
                static_cast<unsigned long>(pulseSnapshot.fallBounces()));
  printPeriods("PULSE RAW rise periods", pulseSnapshot.rawRisePeriods());
  Serial.printf("PULSE VERIFIED widths=%lu references=%lu rejected_high=%lu rejected_period=%lu gaps=%lu timeouts=%lu late_checks=%lu age=%lu us\n",
                static_cast<unsigned long>(pulseSnapshot.verifiedPulses()),
                static_cast<unsigned long>(pulseSnapshot.references()),
                static_cast<unsigned long>(pulseSnapshot.rejectedHigh()),
                static_cast<unsigned long>(pulseSnapshot.rejectedPeriod()),
                static_cast<unsigned long>(pulseSnapshot.gaps()),
                static_cast<unsigned long>(pulseSnapshot.timeouts()),
                static_cast<unsigned long>(pulseSnapshot.lateChecks()),
                static_cast<unsigned long>(pulseSnapshot.referenceAge(nowUs)));
  printPeriods("PULSE HIGH widths", pulseSnapshot.highWidths());
  printPeriods("PULSE VERIFIED periods", pulseSnapshot.referencePeriods());
  printPeriods("PULSE validation delay", pulseSnapshot.validationDelays());
  Serial.printf("PULSE valid_streak=%u qualified_sync=%s (diagnostic only; edge-to-AC-zero offset unknown)\n",
                static_cast<unsigned>(pulseSnapshot.validStreak()),
                pulseSnapshot.qualifiedSync(nowUs) ? "valid" : "invalid");
  Serial.println("LEGACY RISING-only candidate filter (comparison):");
  Serial.printf("RAW edges=%lu short(<8000us)=%lu long(>12000us)=%lu last_short=%lu us age=%lu us\n",
                static_cast<unsigned long>(snapshot.rawEdges()),
                static_cast<unsigned long>(snapshot.rawShortIntervals()),
                static_cast<unsigned long>(snapshot.rawLongIntervals()),
                static_cast<unsigned long>(snapshot.lastRawShortUs()),
                static_cast<unsigned long>(snapshot.rawAge(nowUs)));
  printPeriods("RAW periods", snapshot.rawPeriods());
  Serial.printf("FILTER candidate_edges=%lu rejected_short=%lu last_rejected=%lu us gaps=%lu timeouts=%lu age=%lu us\n",
                static_cast<unsigned long>(snapshot.candidateEdges()),
                static_cast<unsigned long>(snapshot.rejectedShort()),
                static_cast<unsigned long>(snapshot.lastRejectedShortUs()),
                static_cast<unsigned long>(snapshot.gaps()),
                static_cast<unsigned long>(snapshot.timeouts()),
                static_cast<unsigned long>(snapshot.candidateAge(nowUs)));
  printPeriods("FILTER periods", snapshot.candidatePeriods());
  Serial.printf("FILTER candidate_streak=%u clean_streak=%u candidate_sync=%s qualified_sync=%s (diagnostic only)\n",
                static_cast<unsigned>(snapshot.candidateStreak()),
                static_cast<unsigned>(snapshot.cleanStreak()),
                snapshot.filteredSync(nowUs) ? "valid" : "invalid",
                snapshot.qualifiedSync(nowUs) ? "valid" : "invalid");
}

void pollSerial() {
  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r' || c == '\n') {
      if (!commandLength) continue;
      command[commandLength] = '\0';
      if (std::strcmp(command, "STATUS") == 0) printStatus();
      else if (std::strcmp(command, "HELP") == 0)
        Serial.println("Commands: STATUS | HELP. No gate-enable command exists.");
      else Serial.println("DENIED: use STATUS or HELP");
      commandLength = 0;
    } else if (commandLength + 1 < sizeof(command)) {
      command[commandLength++] = c;
    } else {
      commandLength = 0;
      Serial.println("DENIED: command too long");
    }
  }
}
}  // namespace

void setup() {
  holdGatesLow();
  Serial.begin(115200);
  pinMode(BoardConfig::kZeroCrossInput, INPUT);
  validationTimer = timerBegin(1000000);
  if (!validationTimer) {
    Serial.println("ERROR: stability timer unavailable; qualified synchronization disabled");
    return;
  }
  timerAttachInterrupt(validationTimer, validationTimerIsr);
  timerStop(validationTimer);
  validationTimerReady = true;
  portENTER_CRITICAL(&crossMux);
  const std::uint32_t nowUs = micros();
  pulse.begin(nowUs,
              gpio_get_level(static_cast<gpio_num_t>(BoardConfig::kZeroCrossInput)) != 0);
  armValidationTimer(nowUs);
  portEXIT_CRITICAL(&crossMux);
  attachInterrupt(digitalPinToInterrupt(BoardConfig::kZeroCrossInput), zeroCrossIsr, CHANGE);
  Serial.println("ZERO CROSS DIAGNOSTIC ready; GPIO25/26/23 LOW; type STATUS");
}

void loop() {
  portENTER_CRITICAL(&crossMux);
  const std::uint32_t nowUs = micros();
  filter.onTick(nowUs);
  portEXIT_CRITICAL(&crossMux);
  for (int pin : BoardConfig::kTriacGateDriverOutputs) digitalWrite(pin, LOW);
  pollSerial();
  delay(1);
}
