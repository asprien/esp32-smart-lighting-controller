#include "BoardConfig.h"
#include "FirmwareController.h"
#include "SingleLampPolicy.h"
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
hw_timer_t* gateTimer = nullptr;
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
volatile std::uint32_t pastDueSkips = 0;
volatile std::uint32_t staleSkips = 0;
volatile std::uint32_t scheduledPulses = 0;
volatile std::uint32_t lastValidationAgeUs = 0;
volatile std::uint32_t maxQueueLagUs = 0;
volatile std::uint32_t lastQueueLagUs = 0;
volatile std::uint32_t maxGateLateUs = 0;
volatile std::uint64_t totalGateLateUs = 0;
volatile std::uint32_t maxGateHighUs = 0;
volatile bool sessionActive = false;
volatile std::uint32_t sessionStartUs = 0;
volatile bool gateAllowed = false;
volatile bool gateArmed = false;
volatile bool gateHigh = false;
volatile std::uint32_t gateDelayUs = single_lamp::kHalfCycleUs;
volatile std::uint32_t gateDueUs = 0;
volatile std::uint32_t highStartUs = 0;
volatile std::uint32_t pulseCount = 0;
volatile StopReason stopReason = StopReason::None;
volatile bool stopNotice = false;
char commandBuffer[48]{};
std::size_t commandLength = 0;

bool IRAM_ATTR reached(std::uint32_t now, std::uint32_t due) {
  return static_cast<std::int32_t>(now - due) >= 0;
}

// gateMux is held by all callers. A stopped timer cannot carry an old alarm
// into a new half-cycle or a later serial authorization.
void IRAM_ATTR closeGate() {
  const bool wasArmed = gateArmed;
  gateArmed = false;
  gateHigh = false;
  gpio_set_level(static_cast<gpio_num_t>(BoardConfig::kTriacGateDriverOutputs[0]), 0);
  if (wasArmed && gateTimer) timerStop(gateTimer);
}

void IRAM_ATTR stopSession(StopReason reason) {
  const bool wasActive = sessionActive;
  sessionActive = false;
  gateAllowed = false;
  closeGate();
  if (wasActive) {
    stopReason = reason;
    stopNotice = true;
  }
}

bool IRAM_ATTR sessionExpired(std::uint32_t now) {
  return now - sessionStartUs >= single_lamp::kSessionDurationUs;
}

void IRAM_ATTR gateTimerIsr() {
  portENTER_CRITICAL_ISR(&gateMux);
  const std::uint32_t now = micros();
  if (sessionActive && (!crossSynchronized || now - lastCrossUs > kCrossTimeoutUs)) {
    stopSession(StopReason::SyncLost);
  } else if (!sessionActive || !gateAllowed || !gateArmed) {
    closeGate();
  } else if (sessionExpired(now)) {
    stopSession(StopReason::Duration);
  } else if (!gateHigh) {
    if (!reached(now, gateDueUs) || now - gateDueUs > kMaxLateUs) {
      stopSession(StopReason::RuntimeFault);
    } else {
      const std::uint32_t lateUs = now - gateDueUs;
      if (lateUs > maxGateLateUs) maxGateLateUs = lateUs;
      totalGateLateUs = totalGateLateUs + lateUs;
      gateHigh = true;
      gpio_set_level(static_cast<gpio_num_t>(BoardConfig::kTriacGateDriverOutputs[0]), 1);
      highStartUs = micros();
      timerAlarm(gateTimer, timerRead(gateTimer) + BoardConfig::kGatePulseWidthUs, false, 0);
    }
  } else if (now - highStartUs > kMaxHighUs) {
    stopSession(StopReason::PulseOverrun);
  } else {
    const std::uint32_t widthUs = now - highStartUs;
    if (widthUs > maxGateHighUs) maxGateHighUs = widthUs;
    closeGate();
    pulseCount = pulseCount + 1;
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
  while (xQueueReceive(frameQueue, &frame, 0) == pdTRUE) {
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
    if (gateHigh) stopSession(StopReason::PulseOverrun);
    closeGate();
    validator.onFrame(frame.doneUs, segments, count, frame.last && !frame.truncated,
                      frame.terminalLow);
    const std::uint32_t now = micros();
    lastQueueLagUs = now - frame.doneUs;
    if (lastQueueLagUs > maxQueueLagUs) maxQueueLagUs = lastQueueLagUs;
    crossSynchronized = validator.qualifiedSync(now);
    lastCrossUs = validator.lastRiseEstimateUs();
    if (!crossSynchronized) {
      if (sessionActive) stopSession(StopReason::InvalidCross);
    } else if (sessionActive && sessionExpired(now)) {
      stopSession(StopReason::Duration);
    } else if (sessionActive && gateAllowed && gateTimer) {
      lastValidationAgeUs = now - lastCrossUs;
      const auto plan = single_lamp::planVerifiedGate(lastCrossUs, now, gateDelayUs);
      if (plan.result == single_lamp::GatePlanResult::Ready) {
        timerWrite(gateTimer, 0);
        gateDueUs = plan.dueUs;
        gateArmed = true;
        timerAlarm(gateTimer, plan.waitUs, false, 0);
        timerStart(gateTimer);
        scheduledPulses = scheduledPulses + 1;
      } else if (plan.result == single_lamp::GatePlanResult::PastDue) {
        pastDueSkips = pastDueSkips + 1;
      } else {
        staleSkips = staleSkips + 1;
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
void afterWebCommand(int, bool) {
  const auto* state = controller.core().getChannel(single_lamp::kPhysicalChannel);
  portENTER_CRITICAL(&gateMux);
  if (state->mode != lighting::Mode::Manual || state->manualCommandPercent == 0) {
    gateAllowed = false;
    closeGate();
  }
  portEXIT_CRITICAL(&gateMux);
}

void publishTiming() {
  const auto* state = controller.core().getChannel(single_lamp::kPhysicalChannel);
  const auto* output = controller.output(single_lamp::kPhysicalChannel);
  const bool allowed = single_lamp::maySchedule(single_lamp::kPhysicalChannel, *state, *output);
  portENTER_CRITICAL(&gateMux);
  gateDelayUs = output->triggerDelayUs;
  gateAllowed = allowed;
  if (!allowed) closeGate();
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
  std::uint32_t pulses;
  portENTER_CRITICAL(&gateMux);
  if (!stopNotice) {
    portEXIT_CRITICAL(&gateMux);
    return;
  }
  stopNotice = false;
  reason = stopReason;
  pulses = pulseCount;
  portEXIT_CRITICAL(&gateMux);
  Serial.printf("CLOSED: %s; GPIO25/26/23 LOW; re-enable required; pulses=%lu\n",
                reasonText(reason), static_cast<unsigned long>(pulses));
}

void printStatus() {
  bool active, synchronized, high;
  std::uint32_t elapsed, pulses;
  portENTER_CRITICAL(&gateMux);
  const std::uint32_t now = micros();
  active = sessionActive;
  synchronized = crossSynchronized && now - lastCrossUs <= kCrossTimeoutUs;
  high = gateHigh;
  elapsed = active ? (now - sessionStartUs) / 1000000 : 0;
  pulses = pulseCount;
  portEXIT_CRITICAL(&gateMux);
  Serial.printf("STATUS hardware=%s rmt27=%s web=%s sync=%s session=%s remaining=%lu s GPIO25=%s GPIO26=LOW GPIO23=LOW pulses=%lu\n",
                hardwareReady ? "ready" : "fault", rmtReady ? "ready" : "fault",
                webReady ? "ready" : "fault",
                synchronized ? "valid" : "invalid", active ? "enabled" : "locked",
                static_cast<unsigned long>(active && elapsed < 120 ? 120 - elapsed : 0),
                high ? "PULSE" : "LOW", static_cast<unsigned long>(pulses));
}

void printDiagnostics() {
  processRmtFrames();
  std::uint32_t age, past, stale, scheduled, validationAge, queueLag, queueLagMax;
  std::uint32_t gateLateMax, gateHighMax, pulses;
  std::uint64_t gateLateTotal;
  bool synchronized;
  portENTER_CRITICAL(&gateMux);
  synchronized = crossSynchronized;
  age = validator.referenceAge(micros());
  past = pastDueSkips;
  stale = staleSkips;
  scheduled = scheduledPulses;
  validationAge = lastValidationAgeUs;
  queueLag = lastQueueLagUs;
  queueLagMax = maxQueueLagUs;
  gateLateMax = maxGateLateUs;
  gateHighMax = maxGateHighUs;
  gateLateTotal = totalGateLateUs;
  pulses = pulseCount;
  portEXIT_CRITICAL(&gateMux);
  Serial.printf("RMT GPIO27 callbacks=%lu frames=%lu verified=%lu references=%lu malformed=%lu width_rejects=%lu early=%lu gaps=%lu timeouts=%lu queue_drops=%lu rearm_errors=%lu faults=%lu\n",
                static_cast<unsigned long>(rmtCallbacks),
                static_cast<unsigned long>(validator.frames()),
                static_cast<unsigned long>(validator.shapeVerified()),
                static_cast<unsigned long>(validator.references()),
                static_cast<unsigned long>(validator.malformed()),
                static_cast<unsigned long>(validator.widthRejects()),
                static_cast<unsigned long>(validator.early()),
                static_cast<unsigned long>(validator.gaps()),
                static_cast<unsigned long>(validator.timeouts()),
                static_cast<unsigned long>(queueDrops),
                static_cast<unsigned long>(rearmErrors),
                static_cast<unsigned long>(validator.captureFaults()));
  const auto& width = validator.widths();
  const auto& period = validator.periods();
  Serial.printf("RMT HIGH n=%lu min=%lu avg=%.1f max=%lu us; period n=%lu min=%lu avg=%.1f max=%lu us\n",
                static_cast<unsigned long>(width.count),
                static_cast<unsigned long>(width.count ? width.minimum : 0),
                width.count ? static_cast<double>(width.total) / width.count : 0.0,
                static_cast<unsigned long>(width.maximum),
                static_cast<unsigned long>(period.count),
                static_cast<unsigned long>(period.count ? period.minimum : 0),
                period.count ? static_cast<double>(period.total) / period.count : 0.0,
                static_cast<unsigned long>(period.maximum));
  Serial.printf("RMT streak=%u sync=%s reference_age=%lu us last_validation_age=%lu us scheduled=%lu past_due_skips=%lu stale_skips=%lu\n",
                static_cast<unsigned>(validator.validStreak()),
                synchronized && age <= kCrossTimeoutUs ? "valid" : "invalid",
                static_cast<unsigned long>(age), static_cast<unsigned long>(validationAge),
                static_cast<unsigned long>(scheduled), static_cast<unsigned long>(past),
                static_cast<unsigned long>(stale));
  Serial.printf("TIMING queue_lag_last/max=%lu/%lu us gate_late_avg/max=%.1f/%lu us gate_HIGH_max=%lu us (software timestamps; AC offset and RMT ISR latency unmeasured)\n",
                static_cast<unsigned long>(queueLag), static_cast<unsigned long>(queueLagMax),
                pulses ? static_cast<double>(gateLateTotal) / pulses : 0.0,
                static_cast<unsigned long>(gateLateMax), static_cast<unsigned long>(gateHighMax));
  Serial.println("RMT completion follows HIGH+1500us LOW; ISR latency and AC-zero offset unknown. Past deadlines are skipped, never fired late.");
}

void processCommand(const char* line) {
  if (std::strcmp(line, "HELP") == 0) {
    Serial.println("Commands: STATUS | DIAG | ENABLE CH1 120 | DISABLE | HELP");
    Serial.println("ENABLE requires validated RMT H11AA1 sync, web panel ready and CH1 OFF; expires after 120 s.");
    Serial.println("Only CH1 MANUAL may pulse. CH2/CH3 always LOW. Use only in supervised 24 V AC lab.");
    Serial.println("Low phase delays (especially 100%) may be skipped after RMT validation; see DIAG.");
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
  if (std::strcmp(line, "ENABLE CH1 120") != 0) {
    Serial.println("DENIED: use HELP");
    return;
  }
  if (!hardwareReady || !rmtReady || validator.fault() || !webReady || !controllerMutex ||
      xSemaphoreTake(controllerMutex, pdMS_TO_TICKS(100)) != pdTRUE) {
    Serial.println("DENIED: hardware, web panel or controller unavailable");
    return;
  }
  const auto* state = controller.core().getChannel(single_lamp::kPhysicalChannel);
  const bool off = state->mode == lighting::Mode::Off;
  bool enabled = false;
  portENTER_CRITICAL(&gateMux);
  if (off && !sessionActive && crossSynchronized &&
      micros() - lastCrossUs <= kCrossTimeoutUs && gateTimer) {
    controller.core().setManualCommandPercent(single_lamp::kPhysicalChannel, 0);
    closeGate();
    gateAllowed = false;
    pulseCount = 0;
    sessionStartUs = micros();
    sessionActive = true;
    enabled = true;
  }
  portEXIT_CRITICAL(&gateMux);
  xSemaphoreGive(controllerMutex);
  Serial.println(enabled ? "ENABLED: CH1 only for 120 s; still OFF until web MANUAL command" :
                           "DENIED: CH1 must be OFF and zero-cross sync valid");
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
  gateTimer = timerBegin(1000000);
  hardwareReady = controllerMutex && gateTimer && timerGetFrequency(gateTimer) == 1000000;
  if (hardwareReady) {
    timerAttachInterrupt(gateTimer, gateTimerIsr);
    timerStop(gateTimer);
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
  if (hardwareReady && rmtReady) {
    webReady = startWebPanel(controller, controllerMutex, &syncStatus, false,
                             afterWebCommand, physicalStatus);
  }
  Serial.println("SINGLE LAMP TEST: startup OFF; GPIO25/26/23 LOW; main firmware lock unchanged");
  Serial.println(hardwareReady && rmtReady ? "RMT and gate timer ready; type HELP" :
                                            "ERROR: RMT/timer/controller setup failed; outputs LOW");
}

void loop() {
  if (rmtReady) {
    processRmtFrames();
    portENTER_CRITICAL(&gateMux);
    const std::uint32_t nowUs = micros();
    if (sessionActive && sessionExpired(nowUs)) stopSession(StopReason::Duration);
    else if (sessionActive && gateHigh && nowUs - highStartUs > kMaxHighUs) {
      stopSession(StopReason::PulseOverrun);
    }
    portEXIT_CRITICAL(&gateMux);
    digitalWrite(BoardConfig::kTriacGateDriverOutputs[1], LOW);
    digitalWrite(BoardConfig::kTriacGateDriverOutputs[2], LOW);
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
