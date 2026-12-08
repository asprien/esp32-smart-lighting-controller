#include "BoardConfig.h"
#include "FirmwareController.h"
#include "ThreeLampPolicy.h"
#include "WebPanel.h"
#include "ZeroCrossRmtValidator.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/rmt_rx.h>
#include <freertos/queue.h>
#include <cstdio>
#include <cstring>

static_assert(!BoardConfig::kEnablePhysicalGateOutputs,
              "The main firmware gate lock must remain closed");
static_assert(BoardConfig::kGatePulseWidthUs == 100);
static_assert(BoardConfig::kTriacGateDriverOutputs[0] == 25 &&
              BoardConfig::kTriacGateDriverOutputs[1] == 26 &&
              BoardConfig::kTriacGateDriverOutputs[2] == 23);
static_assert(BoardConfig::kZeroCrossInput == 27);

namespace {
constexpr std::uint32_t kCrossTimeoutUs = 15000;
constexpr std::uint32_t kMaxLateUs = 500;
constexpr std::uint32_t kMaxHighUs = 300;
constexpr std::size_t kRxSymbols = 64;
constexpr std::size_t kCopiedSymbols = 8;

struct CapturedFrame {
  std::uint32_t doneUs = 0;
  std::uint16_t count = 0;
  bool last = false;
  bool terminalLow = false;
  bool truncated = false;
  rmt_symbol_word_t symbols[kCopiedSymbols]{};
};

enum class StopReason : std::uint8_t {
  None, Operator, Duration, SyncLost, InvalidCross, PulseOverrun, RuntimeFault
};

lighting::FirmwareController controller;
SemaphoreHandle_t controllerMutex = nullptr;
hw_timer_t* gateTimers[BoardConfig::kChannelCount]{};
portMUX_TYPE gateMux = portMUX_INITIALIZER_UNLOCKED;
bool syncStatus = false;
bool hardwareReady = false;
bool webReady = false;
rmt_channel_handle_t rxChannel = nullptr;
rmt_symbol_word_t rxBuffer[kRxSymbols]{};
rmt_receive_config_t receiveConfig{};
QueueHandle_t frameQueue = nullptr;
zero_cross::RmtValidator validator;
bool rmtReady = false;
volatile std::uint32_t rmtCallbacks = 0;
volatile std::uint32_t queueDrops = 0;
volatile std::uint32_t rearmErrors = 0;
std::uint32_t seenQueueDrops = 0;
std::uint32_t seenRearmErrors = 0;
volatile bool crossSynchronized = false;
volatile std::uint32_t lastCrossUs = 0;
volatile std::uint32_t pastDueSkips[BoardConfig::kChannelCount]{};
volatile std::uint32_t staleSkips[BoardConfig::kChannelCount]{};
volatile std::uint32_t scheduledPulses[BoardConfig::kChannelCount]{};
volatile std::uint32_t lastValidationAgeUs = 0;
volatile std::uint32_t maxQueueLagUs = 0;
volatile std::uint32_t lastQueueLagUs = 0;
volatile std::uint32_t maxQueueWaitUs = 0;
volatile std::uint32_t lastQueueWaitUs = 0;
volatile std::uint32_t maxValidationWorkUs = 0;
volatile std::uint32_t maxQueuedFrames = 0;
volatile std::uint32_t slowQueueFrames = 0;
volatile std::uint32_t maxGateLateUs[BoardConfig::kChannelCount]{};
volatile std::uint64_t totalGateLateUs[BoardConfig::kChannelCount]{};
volatile std::uint32_t maxGateHighUs[BoardConfig::kChannelCount]{};
volatile bool sessionActive = false;
volatile std::uint32_t sessionStartUs = 0;
volatile bool gateAllowed[BoardConfig::kChannelCount]{};
volatile bool gateArmed[BoardConfig::kChannelCount]{};
volatile bool gateHigh[BoardConfig::kChannelCount]{};
volatile std::uint32_t gateDelayUs[BoardConfig::kChannelCount] = {three_lamp::kHalfCycleUs,
                                                                   three_lamp::kHalfCycleUs,
                                                                   three_lamp::kHalfCycleUs};
volatile std::uint32_t gateDueUs[BoardConfig::kChannelCount]{};
volatile std::uint32_t highStartUs[BoardConfig::kChannelCount]{};
volatile std::uint32_t pulseCount[BoardConfig::kChannelCount]{};
volatile StopReason stopReason = StopReason::None;
volatile bool stopNotice = false;
char commandBuffer[48]{};
std::size_t commandLength = 0;

bool IRAM_ATTR reached(std::uint32_t now, std::uint32_t due) {
  return static_cast<std::int32_t>(now - due) >= 0;
}

// gateMux is held by all callers. A stopped timer cannot carry an old alarm
// into a new half-cycle or a later serial authorization.
void IRAM_ATTR closeGate(std::size_t channel) {
  const bool wasArmed = gateArmed[channel];
  gateArmed[channel] = false;
  gateHigh[channel] = false;
  gpio_set_level(static_cast<gpio_num_t>(BoardConfig::kTriacGateDriverOutputs[channel]), 0);
  if (wasArmed && gateTimers[channel]) timerStop(gateTimers[channel]);
}

void IRAM_ATTR closeAllGates() {
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) closeGate(i);
}

void IRAM_ATTR stopSession(StopReason reason) {
  const bool wasActive = sessionActive;
  sessionActive = false;
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) gateAllowed[i] = false;
  closeAllGates();
  if (wasActive) {
    stopReason = reason;
    stopNotice = true;
  }
}

bool IRAM_ATTR sessionExpired(std::uint32_t now) {
  return now - sessionStartUs >= three_lamp::kSessionDurationUs;
}

template <std::size_t Channel>
void IRAM_ATTR gateTimerIsr() {
  portENTER_CRITICAL_ISR(&gateMux);
  const std::uint32_t now = micros();
  if (sessionActive && (!crossSynchronized || now - lastCrossUs > kCrossTimeoutUs)) {
    stopSession(StopReason::SyncLost);
  } else if (!sessionActive || !gateAllowed[Channel] || !gateArmed[Channel]) {
    closeGate(Channel);
  } else if (sessionExpired(now)) {
    stopSession(StopReason::Duration);
  } else if (!gateHigh[Channel]) {
    if (!reached(now, gateDueUs[Channel]) || now - gateDueUs[Channel] > kMaxLateUs) {
      stopSession(StopReason::RuntimeFault);
    } else {
      const std::uint32_t lateUs = now - gateDueUs[Channel];
      if (lateUs > maxGateLateUs[Channel]) maxGateLateUs[Channel] = lateUs;
      totalGateLateUs[Channel] = totalGateLateUs[Channel] + lateUs;
      gateHigh[Channel] = true;
      gpio_set_level(static_cast<gpio_num_t>(BoardConfig::kTriacGateDriverOutputs[Channel]), 1);
      highStartUs[Channel] = micros();
      timerAlarm(gateTimers[Channel], timerRead(gateTimers[Channel]) + BoardConfig::kGatePulseWidthUs, false, 0);
    }
  } else if (now - highStartUs[Channel] > kMaxHighUs) {
    stopSession(StopReason::PulseOverrun);
  } else {
    const std::uint32_t widthUs = now - highStartUs[Channel];
    if (widthUs > maxGateHighUs[Channel]) maxGateHighUs[Channel] = widthUs;
    closeGate(Channel);
    pulseCount[Channel] = pulseCount[Channel] + 1;
  }
  portEXIT_CRITICAL_ISR(&gateMux);
}

bool IRAM_ATTR onRmtDone(rmt_channel_handle_t channel,
                         const rmt_rx_done_event_data_t* event, void*) {
  CapturedFrame frame{};
  frame.doneUs = micros();
  frame.count = static_cast<std::uint16_t>(event->num_symbols);
  frame.last = event->flags.is_last;
  frame.terminalLow = gpio_get_level(static_cast<gpio_num_t>(BoardConfig::kZeroCrossInput)) == 0;
  frame.truncated = event->num_symbols > kCopiedSymbols;
  const std::size_t copyCount = frame.truncated ? kCopiedSymbols : event->num_symbols;
  for (std::size_t i = 0; i < copyCount; ++i) frame.symbols[i] = event->received_symbols[i];
  rmtCallbacks = rmtCallbacks + 1;
  BaseType_t taskWoken = pdFALSE;
  bool fault = xQueueSendFromISR(frameQueue, &frame, &taskWoken) != pdTRUE;
  if (fault) queueDrops = queueDrops + 1;
  if (rmt_receive(channel, rxBuffer, sizeof(rxBuffer), &receiveConfig) != ESP_OK) {
    rearmErrors = rearmErrors + 1;
    fault = true;
  }
  if (fault) {
    portENTER_CRITICAL_ISR(&gateMux);
    crossSynchronized = false;
    stopSession(StopReason::RuntimeFault);
    portEXIT_CRITICAL_ISR(&gateMux);
  }
  return taskWoken == pdTRUE;
}

void processRmtFrames() {
  if (!rmtReady) return;
  if (queueDrops != seenQueueDrops || rearmErrors != seenRearmErrors) {
    seenQueueDrops = queueDrops;
    seenRearmErrors = rearmErrors;
    portENTER_CRITICAL(&gateMux);
    validator.onCaptureFault();
    crossSynchronized = false;
    stopSession(StopReason::RuntimeFault);
    portEXIT_CRITICAL(&gateMux);
  }
  CapturedFrame frame;
  bool first = true;
  while (xQueueReceive(frameQueue, &frame, first ? pdMS_TO_TICKS(2) : 0) == pdTRUE) {
    first = false;
    // Capture this before validation so serial/web scheduling delay can be
    // distinguished from work done after dequeuing the frame.
    const std::uint32_t dequeuedUs = micros();
    const std::uint32_t queueWaitUs = dequeuedUs - frame.doneUs;
    const std::uint32_t queuedFrames = uxQueueMessagesWaiting(frameQueue);
    zero_cross::RmtSegment segments[kCopiedSymbols * 2]{};
    std::size_t count = 0;
    if (!frame.truncated) {
      for (std::size_t i = 0; i < frame.count; ++i) {
        const auto& symbol = frame.symbols[i];
        if (symbol.duration0) segments[count++] = {symbol.duration0, symbol.level0 != 0};
        if (symbol.duration1) segments[count++] = {symbol.duration1, symbol.level1 != 0};
      }
    }
    portENTER_CRITICAL(&gateMux);
    for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
      if (gateHigh[i]) stopSession(StopReason::PulseOverrun);
    }
    closeAllGates();
    validator.onFrame(frame.doneUs, segments, count, frame.last && !frame.truncated,
                      frame.terminalLow);
    const std::uint32_t now = micros();
    lastQueueWaitUs = queueWaitUs;
    if (queueWaitUs > maxQueueWaitUs) maxQueueWaitUs = queueWaitUs;
    if (queueWaitUs > three_lamp::kMaxReferenceAgeUs)
      slowQueueFrames = slowQueueFrames + 1;
    if (queuedFrames > maxQueuedFrames) maxQueuedFrames = queuedFrames;
    const std::uint32_t validationWorkUs = now - dequeuedUs;
    if (validationWorkUs > maxValidationWorkUs) maxValidationWorkUs = validationWorkUs;
    lastQueueLagUs = now - frame.doneUs;
    if (lastQueueLagUs > maxQueueLagUs) maxQueueLagUs = lastQueueLagUs;
    crossSynchronized = validator.qualifiedSync(now);
    lastCrossUs = validator.lastRiseEstimateUs();
    if (!crossSynchronized) {
      if (sessionActive) stopSession(StopReason::InvalidCross);
    } else if (sessionActive && sessionExpired(now)) {
      stopSession(StopReason::Duration);
    } else if (sessionActive) {
      lastValidationAgeUs = now - lastCrossUs;
      for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
        if (!gateAllowed[i] || !gateTimers[i]) continue;
        const auto plan = three_lamp::planVerifiedGate(lastCrossUs, micros(), gateDelayUs[i]);
        if (plan.result == three_lamp::PlanResult::Ready) {
          timerWrite(gateTimers[i], 0);
          // Recheck after timer setup. A queued or preempted frame must not
          // arm a deadline once the verified reference has grown stale.
          const auto armedPlan = three_lamp::planVerifiedGate(lastCrossUs, micros(), gateDelayUs[i]);
          if (armedPlan.result != three_lamp::PlanResult::Ready) {
            if (armedPlan.result == three_lamp::PlanResult::PastDue)
              pastDueSkips[i] = pastDueSkips[i] + 1;
            else staleSkips[i] = staleSkips[i] + 1;
            continue;
          }
          gateDueUs[i] = armedPlan.dueUs;
          gateArmed[i] = true;
          timerAlarm(gateTimers[i], armedPlan.waitUs, false, 0);
          timerStart(gateTimers[i]);
          scheduledPulses[i] = scheduledPulses[i] + 1;
        } else if (plan.result == three_lamp::PlanResult::PastDue) {
          pastDueSkips[i] = pastDueSkips[i] + 1;
        } else {
          staleSkips[i] = staleSkips[i] + 1;
        }
      }
    }
    portEXIT_CRITICAL(&gateMux);
  }
  portENTER_CRITICAL(&gateMux);
  validator.onTick(micros());
  if (!validator.qualifiedSync(micros())) {
    crossSynchronized = false;
    if (sessionActive) stopSession(StopReason::SyncLost);
  }
  portEXIT_CRITICAL(&gateMux);
}

void rmtTask(void*) {
  for (;;) processRmtFrames();
}

void holdAllLow() {
  for (int pin : BoardConfig::kTriacGateDriverOutputs) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
}

float readLight(std::size_t channel) {
  const int raw = analogRead(BoardConfig::kLdrInputs[channel]);
  const int span = BoardConfig::kAdcBright[channel] - BoardConfig::kAdcDark[channel];
  if (span == 0) return 0.0f;
  return constrain(static_cast<float>(raw - BoardConfig::kAdcDark[channel]) / span, 0.0f, 1.0f);
}

bool readSync() {
  portENTER_CRITICAL(&gateMux);
  const bool valid = crossSynchronized && micros() - lastCrossUs <= kCrossTimeoutUs;
  portEXIT_CRITICAL(&gateMux);
  return valid;
}

bool physicalStatus() {
  portENTER_CRITICAL(&gateMux);
  const bool enabled = sessionActive && crossSynchronized &&
                       micros() - lastCrossUs <= kCrossTimeoutUs &&
                       !sessionExpired(micros());
  portEXIT_CRITICAL(&gateMux);
  return enabled;
}

// Called by WebPanel while controllerMutex is held.
void afterWebCommand(int channelOneBased, bool) {
  const std::size_t channel = static_cast<std::size_t>(channelOneBased - 1);
  portENTER_CRITICAL(&gateMux);
  gateAllowed[channel] = false;
  closeGate(channel);  // A changed mode/setting cannot retain an old alarm.
  portEXIT_CRITICAL(&gateMux);
}

void publishTiming() {
  bool allowed[BoardConfig::kChannelCount]{};
  std::uint32_t delay[BoardConfig::kChannelCount]{};
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
    const auto* state = controller.core().getChannel(i);
    const auto* output = controller.output(i);
    allowed[i] = three_lamp::maySchedule(i, *state, *output);
    delay[i] = three_lamp::effectiveDelayUs(output->triggerDelayUs);
  }
  portENTER_CRITICAL(&gateMux);
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
    gateDelayUs[i] = delay[i];
    gateAllowed[i] = allowed[i];
    if (!allowed[i]) closeGate(i);
  }
  portEXIT_CRITICAL(&gateMux);
}

const char* reasonText(StopReason reason) {
  switch (reason) {
    case StopReason::Operator: return "operator DISABLE";
    case StopReason::Duration: return "120 s limit";
    case StopReason::SyncLost: return "zero-cross timeout";
    case StopReason::InvalidCross: return "RMT pulse shape or 9-11 ms period invalid";
    case StopReason::PulseOverrun: return "gate HIGH over 300 us";
    case StopReason::RuntimeFault: return "controller or gate scheduling fault";
    default: return "none";
  }
}

void printStopNotice() {
  StopReason reason;
  std::uint32_t pulses[BoardConfig::kChannelCount]{};
  portENTER_CRITICAL(&gateMux);
  if (!stopNotice) {
    portEXIT_CRITICAL(&gateMux);
    return;
  }
  stopNotice = false;
  reason = stopReason;
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) pulses[i] = pulseCount[i];
  portEXIT_CRITICAL(&gateMux);
  Serial.printf("CLOSED: %s; GPIO25/26/23 LOW; re-enable required; pulses=%lu/%lu/%lu\n",
                reasonText(reason), static_cast<unsigned long>(pulses[0]),
                static_cast<unsigned long>(pulses[1]), static_cast<unsigned long>(pulses[2]));
}

void printStatus() {
  bool active, synchronized, high[BoardConfig::kChannelCount]{};
  std::uint32_t elapsed, pulses[BoardConfig::kChannelCount]{};
  portENTER_CRITICAL(&gateMux);
  const std::uint32_t now = micros();
  active = sessionActive;
  synchronized = crossSynchronized && now - lastCrossUs <= kCrossTimeoutUs;
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
    high[i] = gateHigh[i];
    pulses[i] = pulseCount[i];
  }
  elapsed = active ? (now - sessionStartUs) / 1000000 : 0;
  portEXIT_CRITICAL(&gateMux);
  Serial.printf("STATUS hardware=%s rmt27=%s web=%s sync=%s session=%s remaining=%lu s GPIO25=%s GPIO26=%s GPIO23=%s pulses=%lu/%lu/%lu\n",
                hardwareReady ? "ready" : "fault", rmtReady ? "ready" : "fault",
                webReady ? "ready" : "fault",
                synchronized ? "valid" : "invalid", active ? "enabled" : "locked",
                static_cast<unsigned long>(active && elapsed < 120 ? 120 - elapsed : 0),
                high[0] ? "PULSE" : "LOW", high[1] ? "PULSE" : "LOW",
                high[2] ? "PULSE" : "LOW", static_cast<unsigned long>(pulses[0]),
                static_cast<unsigned long>(pulses[1]), static_cast<unsigned long>(pulses[2]));
}

void printDiagnostics() {
  std::uint32_t age, validationAge, queueLag, queueLagMax;
  std::uint32_t queueWait, queueWaitMax, validationWorkMax, queuedMax, slowFrames;
  std::uint32_t callbacks, drops, rearm;
  std::uint32_t frames, verified, references, malformed, widthRejects, early, gaps, timeouts, faults;
  std::uint8_t streak;
  zero_cross::PeriodStats width, period;
  std::uint32_t past[3], stale[3], scheduled[3], lateMax[3], highMax[3], pulses[3];
  std::uint64_t lateTotal[3];
  bool synchronized, allowed[3];
  portENTER_CRITICAL(&gateMux);
  synchronized = crossSynchronized;
  age = validator.referenceAge(micros());
  validationAge = lastValidationAgeUs;
  queueLag = lastQueueLagUs;
  queueLagMax = maxQueueLagUs;
  queueWait = lastQueueWaitUs;
  queueWaitMax = maxQueueWaitUs;
  validationWorkMax = maxValidationWorkUs;
  queuedMax = maxQueuedFrames;
  slowFrames = slowQueueFrames;
  callbacks = rmtCallbacks;
  drops = queueDrops;
  rearm = rearmErrors;
  frames = validator.frames();
  verified = validator.shapeVerified();
  references = validator.references();
  malformed = validator.malformed();
  widthRejects = validator.widthRejects();
  early = validator.early();
  gaps = validator.gaps();
  timeouts = validator.timeouts();
  faults = validator.captureFaults();
  streak = validator.validStreak();
  width = validator.widths();
  period = validator.periods();
  for (std::size_t i = 0; i < 3; ++i) {
    past[i] = pastDueSkips[i];
    stale[i] = staleSkips[i];
    scheduled[i] = scheduledPulses[i];
    lateMax[i] = maxGateLateUs[i];
    highMax[i] = maxGateHighUs[i];
    lateTotal[i] = totalGateLateUs[i];
    pulses[i] = pulseCount[i];
    allowed[i] = gateAllowed[i];
  }
  portEXIT_CRITICAL(&gateMux);
  Serial.printf("RMT GPIO27 callbacks=%lu frames=%lu verified=%lu references=%lu malformed=%lu width_rejects=%lu early=%lu gaps=%lu timeouts=%lu queue_drops=%lu rearm_errors=%lu faults=%lu\n",
                static_cast<unsigned long>(callbacks), static_cast<unsigned long>(frames),
                static_cast<unsigned long>(verified), static_cast<unsigned long>(references),
                static_cast<unsigned long>(malformed), static_cast<unsigned long>(widthRejects),
                static_cast<unsigned long>(early), static_cast<unsigned long>(gaps),
                static_cast<unsigned long>(timeouts), static_cast<unsigned long>(drops),
                static_cast<unsigned long>(rearm), static_cast<unsigned long>(faults));
  Serial.printf("RMT HIGH n=%lu min=%lu avg=%.1f max=%lu us; period n=%lu min=%lu avg=%.1f max=%lu us\n",
                static_cast<unsigned long>(width.count),
                static_cast<unsigned long>(width.count ? width.minimum : 0),
                width.count ? static_cast<double>(width.total) / width.count : 0.0,
                static_cast<unsigned long>(width.maximum),
                static_cast<unsigned long>(period.count),
                static_cast<unsigned long>(period.count ? period.minimum : 0),
                period.count ? static_cast<double>(period.total) / period.count : 0.0,
                static_cast<unsigned long>(period.maximum));
  Serial.printf("RMT streak=%u sync=%s reference_age=%lu us last_validation_age=%lu us queue_lag_last/max=%lu/%lu us\n",
                static_cast<unsigned>(streak),
                synchronized && age <= kCrossTimeoutUs ? "valid" : "invalid",
                static_cast<unsigned long>(age), static_cast<unsigned long>(validationAge),
                static_cast<unsigned long>(queueLag), static_cast<unsigned long>(queueLagMax));
  Serial.printf("RMT queue_wait_last/max=%lu/%lu us slow_over_3000=%lu queued_max=%lu validation_work_max=%lu us; queue_lag includes validation; maxima since boot\n",
                static_cast<unsigned long>(queueWait), static_cast<unsigned long>(queueWaitMax),
                static_cast<unsigned long>(slowFrames), static_cast<unsigned long>(queuedMax),
                static_cast<unsigned long>(validationWorkMax));
  for (std::size_t i = 0; i < 3; ++i) {
    Serial.printf("CH%u allowed=%u scheduled=%lu pulses=%lu past_due=%lu stale=%lu gate_late_avg/max=%.1f/%lu us gate_HIGH_max=%lu us\n",
                  static_cast<unsigned>(i + 1), allowed[i],
                  static_cast<unsigned long>(scheduled[i]), static_cast<unsigned long>(pulses[i]),
                  static_cast<unsigned long>(past[i]), static_cast<unsigned long>(stale[i]),
                  pulses[i] ? static_cast<double>(lateTotal[i]) / pulses[i] : 0.0,
                  static_cast<unsigned long>(lateMax[i]), static_cast<unsigned long>(highMax[i]));
  }
  Serial.printf("Physical delay floor=%lu us, model RMS cap=%.1f%%; AC-zero offset and RMT ISR latency unmeasured.\n",
                static_cast<unsigned long>(three_lamp::kMinPhysicalDelayUs),
                three_lamp::maxIdealRmsPercent());
}

void processCommand(const char* line) {
  if (std::strcmp(line, "HELP") == 0) {
    Serial.println("Commands: STATUS | DIAG | ENABLE ALL 120 | DISABLE | HELP");
    Serial.println("ENABLE requires validated RMT sync, web panel ready and ALL channels OFF; expires after 120 s.");
    Serial.println("CH1/2/3 independent MANUAL or AUTO. Physical delay is capped at 3200 us; see DIAG.");
    return;
  }
  if (std::strcmp(line, "STATUS") == 0) { printStatus(); return; }
  if (std::strcmp(line, "DIAG") == 0) { printDiagnostics(); return; }
  if (std::strcmp(line, "DISABLE") == 0) {
    portENTER_CRITICAL(&gateMux);
    stopSession(StopReason::Operator);
    portEXIT_CRITICAL(&gateMux);
    printStopNotice();
    printStatus();
    return;
  }
  if (std::strcmp(line, "ENABLE ALL 120") != 0) {
    Serial.println("DENIED: use HELP");
    return;
  }
  if (!hardwareReady || !rmtReady || !webReady || !controllerMutex ||
      xSemaphoreTake(controllerMutex, pdMS_TO_TICKS(100)) != pdTRUE) {
    Serial.println("DENIED: hardware, web panel or controller unavailable");
    return;
  }
  bool allOff = true;
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i)
    allOff = allOff && controller.core().getChannel(i)->mode == lighting::Mode::Off;
  bool enabled = false;
  portENTER_CRITICAL(&gateMux);
  if (allOff && !sessionActive && !validator.fault() && crossSynchronized &&
      micros() - lastCrossUs <= kCrossTimeoutUs &&
      gateTimers[0] && gateTimers[1] && gateTimers[2]) {
    for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
      controller.core().setManualCommandPercent(i, 0);
      gateAllowed[i] = false;
      pulseCount[i] = 0;
    }
    closeAllGates();
    sessionStartUs = micros();
    sessionActive = true;
    enabled = true;
  }
  portEXIT_CRITICAL(&gateMux);
  xSemaphoreGive(controllerMutex);
  Serial.println(enabled ? "ENABLED: three channels for 120 s; still OFF until web commands" :
                           "DENIED: all channels must be OFF and RMT sync valid");
}

void pollSerial() {
  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r' || c == '\n') {
      if (commandLength) {
        commandBuffer[commandLength] = '\0';
        processCommand(commandBuffer);
        commandLength = 0;
      }
    } else if (commandLength + 1 < sizeof(commandBuffer)) {
      commandBuffer[commandLength++] = c;
    } else {
      commandLength = 0;
      Serial.println("DENIED: command too long");
    }
  }
}
}  // namespace

void setup() {
  holdAllLow();
  Serial.begin(115200);
  controllerMutex = xSemaphoreCreateMutex();
  for (int pin : BoardConfig::kLdrInputs) pinMode(pin, INPUT);
  hardwareReady = controllerMutex != nullptr;
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
    gateTimers[i] = timerBegin(1000000);
    hardwareReady = hardwareReady && gateTimers[i] &&
                    timerGetFrequency(gateTimers[i]) == 1000000;
  }
  hardwareReady = hardwareReady && gateTimers[0] != gateTimers[1] &&
                  gateTimers[0] != gateTimers[2] && gateTimers[1] != gateTimers[2];
  if (hardwareReady) {
    timerAttachInterrupt(gateTimers[0], gateTimerIsr<0>);
    timerAttachInterrupt(gateTimers[1], gateTimerIsr<1>);
    timerAttachInterrupt(gateTimers[2], gateTimerIsr<2>);
    for (auto* timer : gateTimers) timerStop(timer);
  }
  frameQueue = xQueueCreate(32, sizeof(CapturedFrame));
  if (frameQueue) {
    rmt_rx_channel_config_t config{};
    config.gpio_num = static_cast<gpio_num_t>(BoardConfig::kZeroCrossInput);
    config.clk_src = RMT_CLK_SRC_APB;
    config.resolution_hz = 1000000;
    config.mem_block_symbols = kRxSymbols;
    receiveConfig.signal_range_min_ns = zero_cross::RmtValidator::kGlitchFilterUs * 1000;
    receiveConfig.signal_range_max_ns = zero_cross::RmtValidator::kIdleUs * 1000;
    rmt_rx_event_callbacks_t callbacks{};
    callbacks.on_recv_done = onRmtDone;
    if (rmt_new_rx_channel(&config, &rxChannel) == ESP_OK &&
        rmt_rx_register_event_callbacks(rxChannel, &callbacks, nullptr) == ESP_OK &&
        rmt_enable(rxChannel) == ESP_OK &&
        rmt_receive(rxChannel, rxBuffer, sizeof(rxBuffer), &receiveConfig) == ESP_OK) {
      rmtReady = true;
    }
  }
  if (rmtReady && xTaskCreatePinnedToCore(rmtTask, "rmt-frames", 4096, nullptr,
                                          3, nullptr, 1) != pdPASS) {
    rmtReady = false;
    hardwareReady = false;
  }
  if (hardwareReady && rmtReady) {
    webReady = startWebPanel(controller, controllerMutex, &syncStatus, false,
                             afterWebCommand, physicalStatus);
  }
  Serial.println("THREE LAMP TEST: startup OFF; GPIO25/26/23 LOW; main firmware lock unchanged");
  Serial.println(hardwareReady && rmtReady ? "RMT and three gate timers ready; type HELP" :
                                            "ERROR: RMT/timer/controller setup failed; outputs LOW");
}

void loop() {
  if (rmtReady) {
    portENTER_CRITICAL(&gateMux);
    const std::uint32_t nowUs = micros();
    if (sessionActive && sessionExpired(nowUs)) stopSession(StopReason::Duration);
    else if (sessionActive) {
      for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i)
        if (gateHigh[i] && nowUs - highStartUs[i] > kMaxHighUs)
          stopSession(StopReason::PulseOverrun);
    }
    portEXIT_CRITICAL(&gateMux);
    const std::uint32_t nowMs = millis();
    static std::uint32_t lastUpdateMs = nowMs;
    if (hardwareReady && nowMs - lastUpdateMs >= 10 && controllerMutex) {
      const float elapsed = (nowMs - lastUpdateMs) / 1000.0f;
      lastUpdateMs = nowMs;
      if (xSemaphoreTake(controllerMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i)
          controller.setRelativeLight(i, readLight(i));
        controller.update(elapsed);
        publishTiming();
        syncStatus = readSync();
        xSemaphoreGive(controllerMutex);
      } else {
        portENTER_CRITICAL(&gateMux);
        stopSession(StopReason::RuntimeFault);
        portEXIT_CRITICAL(&gateMux);
      }
    }
  }
  printStopNotice();
  pollSerial();
  delay(1);
}
