#include "BoardConfig.h"
#include "FirmwareController.h"
#include "FinalGateAccounting.h"
#include "GatePulseTiming.h"
#include "LdrCalibration.h"
#include "ThreeLampPolicy.h"
#include "WebPanel.h"
#include "ZeroCrossRmtValidator.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/gptimer.h>
#include <driver/rmt_rx.h>
#include <esp_intr_alloc.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <soc/soc_caps.h>
#include <Preferences.h>
#include <cstdio>
#include <cstring>

static_assert(!BoardConfig::kEnablePhysicalGateOutputs,
              "The main firmware gate lock must remain closed");
static_assert(BoardConfig::kGatePulseWidthUs == 100);
static_assert(BoardConfig::kTriacGateDriverOutputs[0] == 25 &&
              BoardConfig::kTriacGateDriverOutputs[1] == 26 &&
              BoardConfig::kTriacGateDriverOutputs[2] == 23);
static_assert(BoardConfig::kZeroCrossInput == 27);
static_assert(SOC_CPU_CORES_NUM == 2);
static_assert(SOC_TIMER_GROUP_TOTAL_TIMERS >= BoardConfig::kChannelCount);

namespace {
constexpr std::uint32_t kCrossTimeoutUs = 15000;
constexpr std::uint32_t kMaxLateUs = 500;
constexpr std::uint32_t kMaxHighUs = 150;
constexpr std::size_t kRxSymbols = 64;
constexpr std::size_t kCopiedSymbols = 8;
constexpr int kGateTimerPriority = 3;
constexpr int kGateTimerCores[BoardConfig::kChannelCount] = {1, 1, 0};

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
lighting::LdrCalibration ldrCalibration;
Preferences calibrationStore;
bool calibrationStoreReady = false;
int lastAdcRaw[BoardConfig::kChannelCount]{};
constexpr const char* kDarkKeys[] = {"d1", "d2", "d3"};
constexpr const char* kBrightKeys[] = {"b1", "b2", "b3"};
constexpr const char* kValidKeys[] = {"v1", "v2", "v3"};
SemaphoreHandle_t controllerMutex = nullptr;
SemaphoreHandle_t validatorMutex = nullptr;
gptimer_handle_t gateTimers[BoardConfig::kChannelCount]{};
bool gateTimerEnabled[BoardConfig::kChannelCount]{};
portMUX_TYPE gateMux = portMUX_INITIALIZER_UNLOCKED;
bool syncStatus = false;
bool hardwareReady = false;
bool webReady = false;
rmt_channel_handle_t rxChannel = nullptr;
rmt_symbol_word_t rxBuffer[kRxSymbols]{};
rmt_receive_config_t receiveConfig{};
QueueHandle_t frameQueue = nullptr;
zero_cross::RmtValidator validator;
bool validatorFault = false;  // Mirrored under gateMux; validator itself uses validatorMutex.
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
volatile std::uint32_t startedPulses[BoardConfig::kChannelCount]{};
volatile std::uint32_t cancelledPulses[BoardConfig::kChannelCount]{};
volatile std::uint32_t abortedPulses[BoardConfig::kChannelCount]{};
volatile std::uint32_t lastValidationAgeUs = 0;
volatile std::uint32_t maxQueueLagUs = 0;
volatile std::uint32_t lastQueueLagUs = 0;
volatile std::uint32_t maxQueueWaitUs = 0;
volatile std::uint32_t lastQueueWaitUs = 0;
volatile std::uint32_t maxValidationWorkUs = 0;
volatile std::uint32_t maxQueuedFrames = 0;
volatile std::uint32_t slowQueueFrames = 0;
volatile std::uint32_t maxGateLateUs[BoardConfig::kChannelCount]{};
volatile std::uint32_t lastGateLateUs[BoardConfig::kChannelCount]{};
volatile std::uint64_t totalGateLateUs[BoardConfig::kChannelCount]{};
volatile std::uint32_t maxGateHighUs[BoardConfig::kChannelCount]{};
volatile std::uint32_t maxOffAlarmLateUs[BoardConfig::kChannelCount]{};
volatile bool sessionActive = false;
volatile bool gateTimerFault = false;
volatile std::uint32_t sessionStartUs = 0;
volatile bool gateAllowed[BoardConfig::kChannelCount]{};
volatile bool gateArmed[BoardConfig::kChannelCount]{};
volatile bool gateHigh[BoardConfig::kChannelCount]{};
volatile std::uint32_t gateDelayUs[BoardConfig::kChannelCount] = {three_lamp::kHalfCycleUs,
                                                                   three_lamp::kHalfCycleUs,
                                                                   three_lamp::kHalfCycleUs};
volatile std::uint32_t gateDueUs[BoardConfig::kChannelCount]{};
volatile std::uint32_t highStartUs[BoardConfig::kChannelCount]{};
volatile std::uint32_t highOnAfterUs[BoardConfig::kChannelCount]{};
volatile std::uint64_t onAlarmCount[BoardConfig::kChannelCount]{};
volatile std::uint64_t offAlarmCount[BoardConfig::kChannelCount]{};
volatile std::uint32_t pulseCount[BoardConfig::kChannelCount]{};
enum class OverrunSource : std::uint8_t { None, TimerIsr, Watchdog, NextFrame };
struct OverrunSnapshot {
  std::uint8_t channel = 0;
  OverrunSource source = OverrunSource::None;
  std::uint32_t lowerUs = 0;
  std::uint32_t upperUs = 0;
  std::uint32_t alarmLateUs = 0;
  std::uint32_t gateDueUs = 0;
  std::uint32_t gateLateUs = 0;
  std::uint32_t referenceAgeUs = 0;
  std::uint32_t queueWaitUs = 0;
  bool widthAmbiguous = false;
};
OverrunSnapshot overrun{};
volatile StopReason stopReason = StopReason::None;
volatile bool stopNotice = false;
char commandBuffer[48]{};
std::size_t commandLength = 0;

bool IRAM_ATTR reached(std::uint32_t now, std::uint32_t due) {
  return static_cast<std::int32_t>(now - due) >= 0;
}

// gateMux is held by all callers. A stopped timer cannot carry an old alarm
// into a new half-cycle or a later serial authorization.
void IRAM_ATTR closeGate(std::size_t channel, bool completed = false) {
  const bool wasArmed = gateArmed[channel];
  const bool wasHigh = gateHigh[channel];
  gateArmed[channel] = false;
  gateHigh[channel] = false;
  gpio_set_level(static_cast<gpio_num_t>(BoardConfig::kTriacGateDriverOutputs[channel]), 0);
  if (wasArmed && gateTimers[channel] &&
      gptimer_stop(gateTimers[channel]) != ESP_OK) gateTimerFault = true;
  if (wasArmed) {
    if (completed && wasHigh) pulseCount[channel] = pulseCount[channel] + 1;
    else if (wasHigh) abortedPulses[channel] = abortedPulses[channel] + 1;
    else cancelledPulses[channel] = cancelledPulses[channel] + 1;
  }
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

std::uint32_t IRAM_ATTR offAlarmLateUs(std::size_t channel) {
  std::uint64_t count = 0;
  if (!gateTimers[channel] ||
      gptimer_get_raw_count(gateTimers[channel], &count) != ESP_OK) return UINT32_MAX;
  return count >= offAlarmCount[channel] ?
      static_cast<std::uint32_t>(count - offAlarmCount[channel]) : 0;
}

// Caller holds gateMux and has already written LOW. The two timestamp bounds
// bracket the GPIO write calls; only a scope can establish the pin's exact width.
void IRAM_ATTR stopForOverrun(std::size_t channel, OverrunSource source,
                             std::uint32_t beforeLowUs, std::uint32_t afterLowUs,
                             std::uint32_t alarmLateUs) {
  if (!sessionActive || !gateHigh[channel]) return;
  overrun.channel = static_cast<std::uint8_t>(channel + 1);
  overrun.source = source;
  const auto width = gate_pulse::bounds(highStartUs[channel], highOnAfterUs[channel],
                                         beforeLowUs, afterLowUs);
  overrun.lowerUs = width.lowerUs;
  overrun.upperUs = width.upperUs;
  overrun.alarmLateUs = alarmLateUs;
  overrun.gateDueUs = gateDueUs[channel];
  overrun.gateLateUs = lastGateLateUs[channel];
  overrun.referenceAgeUs = afterLowUs - lastCrossUs;
  overrun.queueWaitUs = lastQueueWaitUs;
  overrun.widthAmbiguous = gate_pulse::mustClose(width, kMaxHighUs) &&
                           !gate_pulse::definitelyOver(width, kMaxHighUs);
  if (width.upperUs > maxGateHighUs[channel]) maxGateHighUs[channel] = width.upperUs;
  stopSession(StopReason::PulseOverrun);
}

template <std::size_t Channel>
bool IRAM_ATTR gateTimerIsr(gptimer_handle_t, const gptimer_alarm_event_data_t* event, void*) {
  // The OFF edge must not wait for the shared three-channel gate lock. The
  // timer ISR is the only path that can raise this channel; other paths only
  // lower it. The lock still serializes accounting and rearming.
  const bool wasHigh = gateHigh[Channel];
  const std::uint32_t beforeLowUs = micros();
  if (wasHigh)
    gpio_set_level(static_cast<gpio_num_t>(BoardConfig::kTriacGateDriverOutputs[Channel]), 0);
  const std::uint32_t now = micros();
  const std::uint32_t alarmLateUs = wasHigh && event->count_value >= event->alarm_value ?
      static_cast<std::uint32_t>(event->count_value - event->alarm_value) : 0;
  portENTER_CRITICAL_ISR(&gateMux);
  const std::uint64_t expectedAlarm = gateHigh[Channel] ?
      offAlarmCount[Channel] : onAlarmCount[Channel];
  if (gateTimerFault) {
    stopSession(StopReason::RuntimeFault);
  } else if (gateArmed[Channel] &&
             !gate_pulse::alarmMatches(event->alarm_value, expectedAlarm)) {
    stopSession(StopReason::RuntimeFault);  // Delayed alarm from an earlier half-cycle.
  } else if (sessionActive && (!crossSynchronized || now - lastCrossUs > kCrossTimeoutUs)) {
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
      lastGateLateUs[Channel] = lateUs;
      if (lateUs > maxGateLateUs[Channel]) maxGateLateUs[Channel] = lateUs;
      totalGateLateUs[Channel] = totalGateLateUs[Channel] + lateUs;
      // Arm the OFF edge before raising GPIO. This avoids adding the alarm
      // setup time to a nominal 100 us HIGH pulse.
      std::uint64_t count = 0;
      if (gptimer_get_raw_count(gateTimers[Channel], &count) != ESP_OK) {
        gateTimerFault = true;
        stopSession(StopReason::RuntimeFault);
      } else {
        const std::uint64_t offCount = count + BoardConfig::kGatePulseWidthUs;
        gptimer_alarm_config_t alarm{};
        alarm.alarm_count = offCount;
        if (gptimer_set_alarm_action(gateTimers[Channel], &alarm) != ESP_OK) {
          gateTimerFault = true;
          stopSession(StopReason::RuntimeFault);
        } else {
          offAlarmCount[Channel] = offCount;
          highStartUs[Channel] = micros();
          gateHigh[Channel] = true;
          gpio_set_level(static_cast<gpio_num_t>(BoardConfig::kTriacGateDriverOutputs[Channel]), 1);
          highOnAfterUs[Channel] = micros();
          startedPulses[Channel] = startedPulses[Channel] + 1;
        }
      }
    }
  } else {
    const std::uint32_t widthUs = now - highStartUs[Channel];
    if (widthUs > maxGateHighUs[Channel]) maxGateHighUs[Channel] = widthUs;
    if (alarmLateUs > maxOffAlarmLateUs[Channel])
      maxOffAlarmLateUs[Channel] = alarmLateUs;
    if (widthUs > kMaxHighUs)
      stopForOverrun(Channel, OverrunSource::TimerIsr, beforeLowUs, now,
                     alarmLateUs);
    else closeGate(Channel, true);
  }
  portEXIT_CRITICAL_ISR(&gateMux);
  return false;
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
    xSemaphoreTake(validatorMutex, portMAX_DELAY);
    validator.onCaptureFault();
    xSemaphoreGive(validatorMutex);
    portENTER_CRITICAL(&gateMux);
    validatorFault = true;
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
      if (gateHigh[i]) {
        const std::uint32_t beforeLowUs = micros();
        gpio_set_level(static_cast<gpio_num_t>(BoardConfig::kTriacGateDriverOutputs[i]), 0);
        stopForOverrun(i, OverrunSource::NextFrame, beforeLowUs, micros(),
                       offAlarmLateUs(i));
      }
    }
    closeAllGates();
    if (gateTimerFault) stopSession(StopReason::RuntimeFault);
    portEXIT_CRITICAL(&gateMux);
    xSemaphoreTake(validatorMutex, portMAX_DELAY);
    validator.onFrame(frame.doneUs, segments, count, frame.last && !frame.truncated,
                      frame.terminalLow);
    const std::uint32_t now = micros();
    const bool qualified = validator.qualifiedSync(now);
    const bool captureFault = validator.fault();
    const std::uint32_t riseUs = validator.lastRiseEstimateUs();
    xSemaphoreGive(validatorMutex);
    portENTER_CRITICAL(&gateMux);
    lastQueueWaitUs = queueWaitUs;
    if (queueWaitUs > maxQueueWaitUs) maxQueueWaitUs = queueWaitUs;
    if (queueWaitUs > three_lamp::kMaxReferenceAgeUs)
      slowQueueFrames = slowQueueFrames + 1;
    if (queuedFrames > maxQueuedFrames) maxQueuedFrames = queuedFrames;
    const std::uint32_t validationWorkUs = now - dequeuedUs;
    if (validationWorkUs > maxValidationWorkUs) maxValidationWorkUs = validationWorkUs;
    lastQueueLagUs = now - frame.doneUs;
    if (lastQueueLagUs > maxQueueLagUs) maxQueueLagUs = lastQueueLagUs;
    crossSynchronized = qualified;
    validatorFault = captureFault;
    lastCrossUs = riseUs;
    if (!crossSynchronized) {
      if (sessionActive) stopSession(StopReason::InvalidCross);
    } else if (sessionActive && sessionExpired(now)) {
      stopSession(StopReason::Duration);
    } else if (sessionActive) {
      lastValidationAgeUs = now - lastCrossUs;
    }
    portEXIT_CRITICAL(&gateMux);
    if (qualified) {
      for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
        portENTER_CRITICAL(&gateMux);
        if (gateTimerFault) stopSession(StopReason::RuntimeFault);
        if (!sessionActive || !crossSynchronized) {
          portEXIT_CRITICAL(&gateMux);
          break;
        }
        if (!gateAllowed[i] || !gateTimers[i]) {
          portEXIT_CRITICAL(&gateMux);
          continue;
        }
        const auto plan = three_lamp::planVerifiedGate(lastCrossUs, micros(), gateDelayUs[i]);
        if (plan.result == three_lamp::PlanResult::Ready) {
          const bool timerReset = gptimer_set_raw_count(gateTimers[i], 0) == ESP_OK;
          // Recheck after timer setup. A queued or preempted frame must not
          // arm a deadline once the verified reference has grown stale.
          const auto armedPlan = three_lamp::planVerifiedGate(lastCrossUs, micros(), gateDelayUs[i]);
          if (!timerReset) {
            gateTimerFault = true;
            stopSession(StopReason::RuntimeFault);
            portEXIT_CRITICAL(&gateMux);
            break;
          }
          if (armedPlan.result != three_lamp::PlanResult::Ready) {
            if (armedPlan.result == three_lamp::PlanResult::PastDue)
              pastDueSkips[i] = pastDueSkips[i] + 1;
            else staleSkips[i] = staleSkips[i] + 1;
            portEXIT_CRITICAL(&gateMux);
            continue;
          }
          gateDueUs[i] = armedPlan.dueUs;
          onAlarmCount[i] = armedPlan.waitUs;
          gptimer_alarm_config_t alarm{};
          alarm.alarm_count = armedPlan.waitUs;
          if (gptimer_set_alarm_action(gateTimers[i], &alarm) != ESP_OK) {
            gateTimerFault = true;
            stopSession(StopReason::RuntimeFault);
            portEXIT_CRITICAL(&gateMux);
            break;
          }
          gateArmed[i] = true;
          scheduledPulses[i] = scheduledPulses[i] + 1;
          if (gptimer_start(gateTimers[i]) != ESP_OK) {
            gateTimerFault = true;
            stopSession(StopReason::RuntimeFault);
            portEXIT_CRITICAL(&gateMux);
            break;
          }
        } else if (plan.result == three_lamp::PlanResult::PastDue) {
          pastDueSkips[i] = pastDueSkips[i] + 1;
        } else {
          staleSkips[i] = staleSkips[i] + 1;
        }
        portEXIT_CRITICAL(&gateMux);
      }
    }
  }
  xSemaphoreTake(validatorMutex, portMAX_DELAY);
  validator.onTick(micros());
  const bool qualified = validator.qualifiedSync(micros());
  const bool captureFault = validator.fault();
  xSemaphoreGive(validatorMutex);
  portENTER_CRITICAL(&gateMux);
  validatorFault = captureFault;
  if (!qualified) {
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
  lastAdcRaw[channel] = raw;
  return ldrCalibration.relative(channel, raw);
}

void loadLdrCalibration() {
  calibrationStoreReady = calibrationStore.begin("ldr-cal-v1", false);
  if (!calibrationStoreReady) return;
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
    if (calibrationStore.getBool(kValidKeys[i], false))
      ldrCalibration.set(i, calibrationStore.getUInt(kDarkKeys[i], 0),
                         calibrationStore.getUInt(kBrightKeys[i], 4095));
  }
}

// WebPanel calls this while controllerMutex is held.
void physicalTelemetry(lighting::PhysicalTelemetry& out) {
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
    out.ldrAdcRaw[i] = lastAdcRaw[i];
    out.ldrAdcDark[i] = ldrCalibration.dark(i);
    out.ldrAdcBright[i] = ldrCalibration.bright(i);
    out.ldrCalibrated[i] = ldrCalibration.calibrated(i);
  }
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
  if (gateTimerFault) stopSession(StopReason::RuntimeFault);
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
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
    portENTER_CRITICAL(&gateMux);
    gateDelayUs[i] = delay[i];
    gateAllowed[i] = allowed[i];
    if (!allowed[i]) closeGate(i);
    if (gateTimerFault) stopSession(StopReason::RuntimeFault);
    portEXIT_CRITICAL(&gateMux);
  }
}

const char* reasonText(StopReason reason) {
  switch (reason) {
    case StopReason::Operator: return "operator DISABLE";
    case StopReason::Duration: return "120 s limit";
    case StopReason::SyncLost: return "zero-cross timeout";
    case StopReason::InvalidCross: return "RMT pulse shape or 9-11 ms period invalid";
    case StopReason::PulseOverrun: return "gate HIGH software upper bound over 150 us";
    case StopReason::RuntimeFault: return "controller or gate scheduling fault";
    default: return "none";
  }
}

const char* overrunSourceText(OverrunSource source) {
  switch (source) {
    case OverrunSource::TimerIsr: return "timer_ISR";
    case OverrunSource::Watchdog: return "loop_watchdog";
    case OverrunSource::NextFrame: return "next_RMT_frame";
    default: return "none";
  }
}

void printStopNotice() {
  StopReason reason;
  OverrunSnapshot incident{};
  std::uint32_t pulses[BoardConfig::kChannelCount]{};
  portENTER_CRITICAL(&gateMux);
  if (!stopNotice) {
    portEXIT_CRITICAL(&gateMux);
    return;
  }
  stopNotice = false;
  reason = stopReason;
  incident = overrun;
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) pulses[i] = pulseCount[i];
  portEXIT_CRITICAL(&gateMux);
  Serial.printf("CLOSED: %s; GPIO25/26/23 LOW; re-enable required; pulses=%lu/%lu/%lu\n",
                reasonText(reason), static_cast<unsigned long>(pulses[0]),
                static_cast<unsigned long>(pulses[1]), static_cast<unsigned long>(pulses[2]));
  if (reason == StopReason::PulseOverrun) {
    Serial.printf("GATE FAULT CH%u source=%s software_HIGH_bounds=%lu..%lu us limit=%lu us classification=%s off_alarm_late=%lu us gate_due=%lu us gate_on_late=%lu us reference_age=%lu us queue_wait_last=%lu us; pin width requires scope\n",
                  static_cast<unsigned>(incident.channel), overrunSourceText(incident.source),
                  static_cast<unsigned long>(incident.lowerUs),
                  static_cast<unsigned long>(incident.upperUs),
                  static_cast<unsigned long>(kMaxHighUs),
                  incident.widthAmbiguous ? "uncertain" : "over_limit",
                  static_cast<unsigned long>(incident.alarmLateUs),
                  static_cast<unsigned long>(incident.gateDueUs),
                  static_cast<unsigned long>(incident.gateLateUs),
                  static_cast<unsigned long>(incident.referenceAgeUs),
                  static_cast<unsigned long>(incident.queueWaitUs));
  }
}

void printStatus() {
  bool active, synchronized, timerFault, high[BoardConfig::kChannelCount]{};
  std::uint32_t elapsed, pulses[BoardConfig::kChannelCount]{};
  portENTER_CRITICAL(&gateMux);
  const std::uint32_t now = micros();
  active = sessionActive;
  timerFault = gateTimerFault;
  synchronized = crossSynchronized && now - lastCrossUs <= kCrossTimeoutUs;
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
    high[i] = gateHigh[i];
    pulses[i] = pulseCount[i];
  }
  elapsed = active ? (now - sessionStartUs) / 1000000 : 0;
  portEXIT_CRITICAL(&gateMux);
  Serial.printf("STATUS hardware=%s rmt27=%s web=%s sync=%s timer_fault=%s session=%s remaining=%lu s GPIO25=%s GPIO26=%s GPIO23=%s pulses=%lu/%lu/%lu\n",
                hardwareReady ? "ready" : "fault", rmtReady ? "ready" : "fault",
                webReady ? "ready" : "fault",
                synchronized ? "valid" : "invalid", timerFault ? "yes" : "no",
                active ? "enabled" : "locked",
                static_cast<unsigned long>(active && elapsed < 120 ? 120 - elapsed : 0),
                high[0] ? "PULSE" : "LOW", high[1] ? "PULSE" : "LOW",
                high[2] ? "PULSE" : "LOW", static_cast<unsigned long>(pulses[0]),
                static_cast<unsigned long>(pulses[1]), static_cast<unsigned long>(pulses[2]));
}

void printDiagnostics() {
  if (!validatorMutex) {
    Serial.println("DIAG unavailable: RMT validator not initialized; outputs LOW");
    return;
  }
  std::uint32_t age, validationAge, queueLag, queueLagMax;
  std::uint32_t queueWait, queueWaitMax, validationWorkMax, queuedMax, slowFrames;
  std::uint32_t callbacks, drops, rearm;
  std::uint32_t frames, verified, references, malformed, widthRejects, early, gaps, timeouts, faults;
  std::uint8_t streak;
  zero_cross::PeriodStats width, period;
  std::uint32_t past[3], stale[3], scheduled[3], started[3], cancelled[3], aborted[3];
  std::uint32_t lateMax[3], highMax[3], offAlarmLateMax[3], pulses[3];
  std::uint64_t lateTotal[3];
  bool synchronized, allowed[3], pending[3], high[3];
  xSemaphoreTake(validatorMutex, portMAX_DELAY);
  age = validator.referenceAge(micros());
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
  xSemaphoreGive(validatorMutex);
  portENTER_CRITICAL(&gateMux);
  synchronized = crossSynchronized;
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
  for (std::size_t i = 0; i < 3; ++i) {
    past[i] = pastDueSkips[i];
    stale[i] = staleSkips[i];
    scheduled[i] = scheduledPulses[i];
    started[i] = startedPulses[i];
    cancelled[i] = cancelledPulses[i];
    aborted[i] = abortedPulses[i];
    lateMax[i] = maxGateLateUs[i];
    highMax[i] = maxGateHighUs[i];
    offAlarmLateMax[i] = maxOffAlarmLateUs[i];
    lateTotal[i] = totalGateLateUs[i];
    pulses[i] = pulseCount[i];
    allowed[i] = gateAllowed[i];
    pending[i] = gateArmed[i];
    high[i] = gateHigh[i];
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
    const final_gate::Counts counts{scheduled[i], started[i], pulses[i],
                                    cancelled[i], aborted[i], pending[i], high[i]};
    Serial.printf("CH%u allowed=%u scheduled=%lu started=%lu pulses=%lu cancelled=%lu aborted=%lu pending=%u account=%s past_due=%lu stale=%lu gate_on_late_avg/max=%.1f/%lu us gate_HIGH_software_upper_max=%lu us off_ISR_late_max=%lu us\n",
                  static_cast<unsigned>(i + 1), allowed[i],
                  static_cast<unsigned long>(scheduled[i]), static_cast<unsigned long>(started[i]),
                  static_cast<unsigned long>(pulses[i]), static_cast<unsigned long>(cancelled[i]),
                  static_cast<unsigned long>(aborted[i]), pending[i],
                  final_gate::consistent(counts) ? "ok" : "FAULT",
                  static_cast<unsigned long>(past[i]), static_cast<unsigned long>(stale[i]),
                  started[i] ? static_cast<double>(lateTotal[i]) / started[i] : 0.0,
                  static_cast<unsigned long>(lateMax[i]), static_cast<unsigned long>(highMax[i]),
                  static_cast<unsigned long>(offAlarmLateMax[i]));
  }
  Serial.printf("Physical delay floor=%lu us, model RMS cap=%.1f%%; AC-zero offset and RMT ISR latency unmeasured.\n",
                static_cast<unsigned long>(three_lamp::kMinPhysicalDelayUs),
                three_lamp::maxIdealRmsPercent());
}

void printInterrupts() {
  Serial.printf("Gate timer IRQ plan: CH1=CPU%d/L%d CH2=CPU%d/L%d CH3=CPU%d/L%d, nonshared\n",
                kGateTimerCores[0], kGateTimerPriority,
                kGateTimerCores[1], kGateTimerPriority,
                kGateTimerCores[2], kGateTimerPriority);
  Serial.println("ESP interrupt allocation dump follows on UART0:");
  Serial.flush();
  const esp_err_t result = esp_intr_dump(stdout);
  std::fflush(stdout);
  Serial.printf("INTR dump=%s\n", esp_err_to_name(result));
}

void processCommand(const char* line) {
  if (std::strcmp(line, "HELP") == 0) {
    Serial.println("Commands: STATUS | DIAG | INTR | CAL SHOW | CAL CHn dark bright | CAL RESET CHn | ENABLE ALL 120 | DISABLE | HELP");
    Serial.println("ENABLE requires validated RMT sync, web panel ready and ALL channels OFF; expires after 120 s.");
    Serial.println("CH1/2/3 independent MANUAL or AUTO. Physical delay is capped at 3200 us; see DIAG.");
    return;
  }
  if (std::strcmp(line, "STATUS") == 0) { printStatus(); return; }
  if (std::strcmp(line, "DIAG") == 0) { printDiagnostics(); return; }
  if (std::strcmp(line, "INTR") == 0) {
    portENTER_CRITICAL(&gateMux);
    const bool locked = !sessionActive;
    portEXIT_CRITICAL(&gateMux);
    if (locked) printInterrupts();
    else Serial.println("DENIED: INTR requires locked session");
    return;
  }
  if (std::strcmp(line, "CAL SHOW") == 0) {
    for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i)
      Serial.printf("CAL CH%u raw=%d dark=%d bright=%d calibrated=%s\n",
                    static_cast<unsigned>(i + 1), lastAdcRaw[i], ldrCalibration.dark(i),
                    ldrCalibration.bright(i), ldrCalibration.calibrated(i) ? "yes" : "no");
    return;
  }
  if (std::strcmp(line, "DISABLE") == 0) {
    portENTER_CRITICAL(&gateMux);
    stopSession(StopReason::Operator);
    portEXIT_CRITICAL(&gateMux);
    printStopNotice();
    printStatus();
    return;
  }
  unsigned calChannel = 0;
  int dark = 0, bright = 0;
  char extra = 0;
  const bool setCalibration = std::sscanf(line, "CAL CH%u %d %d %c",
                                          &calChannel, &dark, &bright, &extra) == 3;
  const bool resetCalibration = std::sscanf(line, "CAL RESET CH%u %c",
                                            &calChannel, &extra) == 1;
  if (setCalibration || resetCalibration) {
    if (calChannel < 1 || calChannel > 3 || !calibrationStoreReady ||
        !controllerMutex || xSemaphoreTake(controllerMutex, pdMS_TO_TICKS(100)) != pdTRUE) {
      Serial.println("DENIED: calibration channel or storage unavailable");
      return;
    }
    bool allOff = true;
    for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i)
      allOff = allOff && controller.core().getChannel(i)->mode == lighting::Mode::Off;
    portENTER_CRITICAL(&gateMux);
    const bool locked = !sessionActive;
    portEXIT_CRITICAL(&gateMux);
    const std::size_t i = calChannel - 1;
    bool ok = false;
    if (locked && allOff) {
      if (resetCalibration) {
        ok = calibrationStore.putBool(kValidKeys[i], false) == 1;
        if (ok) ldrCalibration.reset(i);
      } else {
        lighting::LdrCalibration candidate = ldrCalibration;
        if (candidate.set(i, dark, bright) &&
            calibrationStore.putBool(kValidKeys[i], false) == 1 &&
            calibrationStore.putUInt(kDarkKeys[i], dark) == sizeof(std::uint32_t) &&
            calibrationStore.putUInt(kBrightKeys[i], bright) == sizeof(std::uint32_t) &&
            calibrationStore.putBool(kValidKeys[i], true) == 1) {
          ldrCalibration = candidate;
          ok = true;
        }
      }
    }
    xSemaphoreGive(controllerMutex);
    Serial.println(ok ? "CAL SAVED: ADC endpoints stored; percentages are relative, not lux" :
                        "DENIED: all channels must be OFF, session locked, ADC span >=100 and storage ready");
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
  if (allOff && !sessionActive && !validatorFault && !gateTimerFault && crossSynchronized &&
      micros() - lastCrossUs <= kCrossTimeoutUs &&
      gateTimers[0] && gateTimers[1] && gateTimers[2]) {
    closeAllGates();
    overrun = {};
    for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
      controller.core().setManualCommandPercent(i, 0);
      gateAllowed[i] = false;
      pulseCount[i] = 0;
      scheduledPulses[i] = 0;
      startedPulses[i] = 0;
      cancelledPulses[i] = 0;
      abortedPulses[i] = 0;
      maxGateHighUs[i] = 0;
      maxOffAlarmLateUs[i] = 0;
      maxGateLateUs[i] = 0;
      lastGateLateUs[i] = 0;
      totalGateLateUs[i] = 0;
      pastDueSkips[i] = 0;
      staleSkips[i] = 0;
    }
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

struct TimerInstallRequest {
  gptimer_handle_t timer;
  gptimer_alarm_cb_t callback;
  SemaphoreHandle_t done;
  esp_err_t result = ESP_FAIL;
};

esp_err_t registerAndEnableTimer(TimerInstallRequest& request) {
  gptimer_event_callbacks_t callbacks{};
  callbacks.on_alarm = request.callback;
  const esp_err_t registered =
      gptimer_register_event_callbacks(request.timer, &callbacks, nullptr);
  return registered == ESP_OK ? gptimer_enable(request.timer) : registered;
}

void installTimerOnPinnedCore(void* arg) {
  auto& request = *static_cast<TimerInstallRequest*>(arg);
  request.result = registerAndEnableTimer(request);
  xSemaphoreGive(request.done);
  vTaskDelete(nullptr);
}

esp_err_t installTimer(gptimer_handle_t timer, gptimer_alarm_cb_t callback, int core) {
  TimerInstallRequest request{timer, callback, nullptr, ESP_FAIL};
  if (xPortGetCoreID() == core) return registerAndEnableTimer(request);
  request.done = xSemaphoreCreateBinary();
  if (!request.done) return ESP_ERR_NO_MEM;
  if (xTaskCreatePinnedToCore(installTimerOnPinnedCore, "gate-irq-init", 4096,
                              &request, 4, nullptr, core) != pdPASS) {
    vSemaphoreDelete(request.done);
    return ESP_ERR_NO_MEM;
  }
  // The worker never waits. Do not release a partially installed ISR while
  // it can still be executing on the other core.
  xSemaphoreTake(request.done, portMAX_DELAY);
  const esp_err_t result = request.result;
  vSemaphoreDelete(request.done);
  return result;
}

void releasePartialTimers() {
  holdAllLow();
  gateTimerFault = true;
  for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
    if (!gateTimers[i]) continue;
    if (gateTimerEnabled[i]) {
      const esp_err_t disabled = gptimer_disable(gateTimers[i]);
      if (disabled != ESP_OK) {
        Serial.printf("TIMER CLEANUP CH%u disable=%s; outputs locked LOW\n",
                      static_cast<unsigned>(i + 1), esp_err_to_name(disabled));
        continue;
      }
      gateTimerEnabled[i] = false;
    }
    const esp_err_t removed = gptimer_del_timer(gateTimers[i]);
    if (removed == ESP_OK) {
      gateTimers[i] = nullptr;
      Serial.printf("TIMER CLEANUP CH%u released\n", static_cast<unsigned>(i + 1));
    } else {
      Serial.printf("TIMER CLEANUP CH%u delete=%s; outputs locked LOW\n",
                    static_cast<unsigned>(i + 1), esp_err_to_name(removed));
    }
  }
}
}  // namespace

void setup() {
  holdAllLow();
  Serial.begin(115200);
  loadLdrCalibration();
  controllerMutex = xSemaphoreCreateMutex();
  validatorMutex = xSemaphoreCreateMutex();
  for (int pin : BoardConfig::kLdrInputs) pinMode(pin, INPUT);
  hardwareReady = controllerMutex != nullptr && validatorMutex != nullptr &&
                  calibrationStoreReady;
  bool timerSetupFailed = false;
  for (std::size_t i = 0; hardwareReady && i < BoardConfig::kChannelCount; ++i) {
    gptimer_config_t config{};
    config.clk_src = GPTIMER_CLK_SRC_DEFAULT;
    config.direction = GPTIMER_COUNT_UP;
    config.resolution_hz = 1000000;
    config.intr_priority = kGateTimerPriority;
    config.flags.intr_shared = false;
    const esp_err_t created = gptimer_new_timer(&config, &gateTimers[i]);
    if (created != ESP_OK) {
      Serial.printf("TIMER INIT CH%u create=%s\n", static_cast<unsigned>(i + 1),
                    esp_err_to_name(created));
      hardwareReady = false;
      timerSetupFailed = true;
      break;
    }
    gptimer_alarm_cb_t callback = nullptr;
    switch (i) {
      case 0: callback = gateTimerIsr<0>; break;
      case 1: callback = gateTimerIsr<1>; break;
      default: callback = gateTimerIsr<2>; break;
    }
    const esp_err_t installed = installTimer(gateTimers[i], callback, kGateTimerCores[i]);
    if (installed != ESP_OK) {
      Serial.printf("TIMER INIT CH%u CPU%d/L%d=%s\n",
                    static_cast<unsigned>(i + 1), kGateTimerCores[i],
                    kGateTimerPriority, esp_err_to_name(installed));
      hardwareReady = false;
      timerSetupFailed = true;
      break;
    }
    gateTimerEnabled[i] = true;
    Serial.printf("TIMER INIT CH%u CPU%d/L%d ready\n",
                  static_cast<unsigned>(i + 1), kGateTimerCores[i], kGateTimerPriority);
  }
  hardwareReady = hardwareReady && gateTimers[0] != gateTimers[1] &&
                  gateTimers[0] != gateTimers[2] && gateTimers[1] != gateTimers[2];
  if (!hardwareReady && (gateTimers[0] || gateTimers[1] || gateTimers[2])) {
    Serial.println("TIMER INIT failure: interrupt map before cleanup");
    printInterrupts();
    releasePartialTimers();
    timerSetupFailed = true;
  }
  frameQueue = xQueueCreate(32, sizeof(CapturedFrame));
  if (frameQueue && validatorMutex) {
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
                             afterWebCommand, physicalStatus, physicalTelemetry);
  }
  Serial.println("FINAL HARDWARE: startup OFF; GPIO25/26/23 LOW; main firmware lock unchanged");
  Serial.println(hardwareReady && rmtReady ? "RMT and three gate timers ready; type HELP" :
                                            "ERROR: RMT/timer/controller setup failed; outputs LOW");
  if (timerSetupFailed) {
    Serial.println("TIMER INIT failure: interrupt map after cleanup");
    printInterrupts();
  }
}

void loop() {
  if (rmtReady) {
    portENTER_CRITICAL(&gateMux);
    const std::uint32_t nowUs = micros();
    if (gateTimerFault && sessionActive) stopSession(StopReason::RuntimeFault);
    for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i) {
      const final_gate::Counts counts{scheduledPulses[i], startedPulses[i],
                                      pulseCount[i], cancelledPulses[i],
                                      abortedPulses[i], gateArmed[i], gateHigh[i]};
      if (!final_gate::consistent(counts)) stopSession(StopReason::RuntimeFault);
    }
    if (sessionActive && sessionExpired(nowUs)) stopSession(StopReason::Duration);
    else if (sessionActive) {
      for (std::size_t i = 0; i < BoardConfig::kChannelCount; ++i)
        if (gateHigh[i] && nowUs - highStartUs[i] > kMaxHighUs) {
          const std::uint32_t beforeLowUs = micros();
          gpio_set_level(static_cast<gpio_num_t>(BoardConfig::kTriacGateDriverOutputs[i]), 0);
          stopForOverrun(i, OverrunSource::Watchdog, beforeLowUs, micros(),
                         offAlarmLateUs(i));
          break;
        }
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
