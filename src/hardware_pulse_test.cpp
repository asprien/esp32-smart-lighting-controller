#include "BoardConfig.h"
#include "HardwarePulsePlan.h"

#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>
#include <driver/gpio.h>
#include <driver/mcpwm_prelude.h>
#include <driver/rmt_rx.h>
#include <esp_timer.h>
#include <soc/soc_caps.h>
#include <atomic>
#include <cstdio>
#include <cstring>

#if __has_include("WifiSecrets.local.h")
#include "WifiSecrets.local.h"
#define HAS_LAB_WIFI 1
#else
#define HAS_LAB_WIFI 0
#endif

static_assert(!BoardConfig::kEnablePhysicalGateOutputs);
static_assert(BoardConfig::kGatePulseWidthUs == 100);
static_assert(SOC_MCPWM_TIMERS_PER_GROUP >= BoardConfig::kChannelCount &&
              SOC_MCPWM_OPERATORS_PER_GROUP >= BoardConfig::kChannelCount &&
              SOC_MCPWM_COMPARATORS_PER_OPERATOR >= 2);
static_assert(SOC_RMT_CHANNELS_PER_GROUP >= 1);

namespace {
constexpr std::size_t kChannels = BoardConfig::kChannelCount;
constexpr std::uint32_t kMaximumCallbackLateUs = 500;
constexpr std::uint32_t kMaximumPeriodErrorUs = 1000;
constexpr std::uint32_t kReferenceTimeoutUs = 15000;
constexpr std::uint32_t kTestMaximumSeconds = 10;
constexpr std::uint32_t kTimerPeriodUs = 10000;

struct Event {
  enum class Kind : std::uint8_t { Reference, Start, Stop } kind;
  std::uint64_t expectedUs = 0;
  std::uint64_t callbackUs = 0;
  std::uint32_t delays[kChannels]{};
  std::uint32_t seconds = 0;
};

struct Statistics {
  std::uint32_t frames = 0;
  std::uint32_t armedFrames = 0;
  std::uint32_t stale = 0;
  std::uint32_t periodFaults = 0;
  std::uint32_t callbackLateMaxUs = 0;
  std::uint32_t setupMaxUs = 0;
  std::uint32_t queueDrops = 0;
  std::uint32_t outputFaults = 0;
};

mcpwm_timer_handle_t pulseTimers[kChannels]{};
bool pulseTimerEnabled[kChannels]{};
mcpwm_sync_handle_t resetSync = nullptr;
mcpwm_oper_handle_t operators[kChannels]{};
mcpwm_cmpr_handle_t highComparators[kChannels]{};
mcpwm_cmpr_handle_t lowComparators[kChannels]{};
mcpwm_gen_handle_t generators[kChannels]{};
rmt_channel_handle_t rxChannel = nullptr;
bool rxEnabled = false;
rmt_symbol_word_t rxBuffer[64]{};
rmt_receive_config_t rxReceiveConfig{};
std::atomic<std::uint32_t> rxFrames{0};
std::atomic<std::uint32_t> rxRearmErrors{0};
QueueHandle_t events = nullptr;
esp_timer_handle_t referenceTimer = nullptr;
WebServer loadServer(80);
bool webReady = false;
bool hardwareReady = false;
portMUX_TYPE stateMux = portMUX_INITIALIZER_UNLOCKED;
bool running = false;
bool fault = false;
std::uint64_t expiresUs = 0;
std::uint64_t lastReferenceUs = 0;
std::uint64_t pulseBusyUntilUs = 0;  // Worker only: conservative one-shot FULL time.
std::uint32_t selectedDelays[kChannels]{};
Statistics stats{};
std::atomic<std::uint32_t> callbackDrops{0};
std::atomic<bool> stopRequested{false};
std::uint64_t nextExpectedUs = 0;  // Only the esp_timer callback updates this.
char lineBuffer[64]{};
std::size_t lineLength = 0;

void forceAllLow() {
  for (std::size_t i = 0; i < kChannels; ++i)
    if (generators[i] && mcpwm_generator_set_force_level(generators[i], 0, true) != ESP_OK) {
      portENTER_CRITICAL(&stateMux);
      ++stats.outputFaults;
      fault = true;
      portEXIT_CRITICAL(&stateMux);
    }
}

void closeTest(const char* reason, bool isFault) {
  // One-shot MCPWM hardware also lowers the output at compare OFF/full even
  // if this task is delayed. Software force LOW handles operator/timeout paths.
  forceAllLow();
  portENTER_CRITICAL(&stateMux);
  const bool wasRunning = running;
  running = false;
  if (isFault) fault = true;
  portEXIT_CRITICAL(&stateMux);
  if (wasRunning || isFault) Serial.printf("CLOSED: %s; GPIO25/26/23 forced LOW; re-test required\n", reason);
}

bool installMcpwm() {
  mcpwm_soft_sync_config_t syncConfig{};
  if (mcpwm_new_soft_sync_src(&syncConfig, &resetSync) != ESP_OK) return false;
  for (std::size_t i = 0; i < kChannels; ++i) {
    mcpwm_timer_config_t timerConfig{};
    timerConfig.group_id = 0;
    timerConfig.clk_src = MCPWM_TIMER_CLK_SRC_DEFAULT;
    timerConfig.resolution_hz = 1000000;
    timerConfig.count_mode = MCPWM_TIMER_COUNT_MODE_UP;
    timerConfig.period_ticks = kTimerPeriodUs - 1;
    if (mcpwm_new_timer(&timerConfig, &pulseTimers[i]) != ESP_OK) return false;
    mcpwm_timer_sync_phase_config_t phase{};
    phase.sync_src = resetSync;
    phase.direction = MCPWM_TIMER_DIRECTION_UP;
    if (mcpwm_timer_set_phase_on_sync(pulseTimers[i], &phase) != ESP_OK) return false;
    mcpwm_operator_config_t operatorConfig{};
    operatorConfig.group_id = 0;
    if (mcpwm_new_operator(&operatorConfig, &operators[i]) != ESP_OK ||
        mcpwm_operator_connect_timer(operators[i], pulseTimers[i]) != ESP_OK) return false;
    mcpwm_comparator_config_t comparatorConfig{};
    // With no deferred-update flags, thresholds take effect immediately while
    // the output is force LOW and the one-shot timer is stopped.
    if (mcpwm_new_comparator(operators[i], &comparatorConfig, &highComparators[i]) != ESP_OK ||
        mcpwm_new_comparator(operators[i], &comparatorConfig, &lowComparators[i]) != ESP_OK) return false;
    mcpwm_generator_config_t generatorConfig{};
    generatorConfig.gen_gpio_num = BoardConfig::kTriacGateDriverOutputs[i];
    if (mcpwm_new_generator(operators[i], &generatorConfig, &generators[i]) != ESP_OK ||
        mcpwm_generator_set_force_level(generators[i], 0, true) != ESP_OK ||
        mcpwm_generator_set_action_on_compare_event(
            generators[i], MCPWM_GEN_COMPARE_EVENT_ACTION(
                MCPWM_TIMER_DIRECTION_UP, highComparators[i], MCPWM_GEN_ACTION_HIGH)) != ESP_OK ||
        mcpwm_generator_set_action_on_compare_event(
            generators[i], MCPWM_GEN_COMPARE_EVENT_ACTION(
                MCPWM_TIMER_DIRECTION_UP, lowComparators[i], MCPWM_GEN_ACTION_LOW)) != ESP_OK ||
        mcpwm_generator_set_action_on_timer_event(
            generators[i], MCPWM_GEN_TIMER_EVENT_ACTION(
                MCPWM_TIMER_DIRECTION_UP, MCPWM_TIMER_EVENT_FULL, MCPWM_GEN_ACTION_LOW)) != ESP_OK)
      return false;
  }
  for (std::size_t i = 0; i < kChannels; ++i) {
    pulseTimerEnabled[i] = mcpwm_timer_enable(pulseTimers[i]) == ESP_OK;
    if (!pulseTimerEnabled[i]) return false;
  }
  return true;
}

bool IRAM_ATTR onRmtDone(rmt_channel_handle_t channel,
                         const rmt_rx_done_event_data_t*, void*) {
  ++rxFrames;
  if (rmt_receive(channel, rxBuffer, sizeof(rxBuffer), &rxReceiveConfig) != ESP_OK)
    ++rxRearmErrors;
  return false;
}

bool installRmtRx() {
  rmt_rx_channel_config_t config{};
  config.gpio_num = static_cast<gpio_num_t>(BoardConfig::kZeroCrossInput);
  config.clk_src = RMT_CLK_SRC_APB;
  config.resolution_hz = 1000000;
  config.mem_block_symbols = 64;
  rxReceiveConfig.signal_range_min_ns = 4000;
  rxReceiveConfig.signal_range_max_ns = 9000000;
  rmt_rx_event_callbacks_t callbacks{};
  callbacks.on_recv_done = onRmtDone;
  if (rmt_new_rx_channel(&config, &rxChannel) != ESP_OK) return false;
  if (rmt_rx_register_event_callbacks(rxChannel, &callbacks, nullptr) != ESP_OK) return false;
  rxEnabled = rmt_enable(rxChannel) == ESP_OK;
  return rxEnabled && rmt_receive(rxChannel, rxBuffer, sizeof(rxBuffer),
                                  &rxReceiveConfig) == ESP_OK;
}

void releasePartialHardware() {
  forceAllLow();
  if (rxChannel) {
    if (rxEnabled) rmt_disable(rxChannel);
    rmt_del_channel(rxChannel);
    rxChannel = nullptr;
    rxEnabled = false;
  }
  for (std::size_t i = 0; i < kChannels; ++i) {
    if (pulseTimerEnabled[i]) {
      mcpwm_timer_disable(pulseTimers[i]);
      pulseTimerEnabled[i] = false;
    }
    if (generators[i]) { mcpwm_del_generator(generators[i]); generators[i] = nullptr; }
    if (highComparators[i]) { mcpwm_del_comparator(highComparators[i]); highComparators[i] = nullptr; }
    if (lowComparators[i]) { mcpwm_del_comparator(lowComparators[i]); lowComparators[i] = nullptr; }
    if (operators[i]) { mcpwm_del_operator(operators[i]); operators[i] = nullptr; }
    if (pulseTimers[i]) { mcpwm_del_timer(pulseTimers[i]); pulseTimers[i] = nullptr; }
  }
  if (resetSync) { mcpwm_del_sync_src(resetSync); resetSync = nullptr; }
  for (int pin : BoardConfig::kTriacGateDriverOutputs) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
}

void onReference(void*) {
  const std::uint64_t now = static_cast<std::uint64_t>(esp_timer_get_time());
  Event event{};
  event.kind = Event::Kind::Reference;
  event.expectedUs = nextExpectedUs;
  event.callbackUs = now;
  nextExpectedUs += hardware_pulse::kReferencePeriodUs;
  if (xQueueSend(events, &event, 0) != pdTRUE) ++callbackDrops;
}

void processReference(const Event& event) {
  portENTER_CRITICAL(&stateMux);
  ++stats.frames;
  const bool active = running;
  const bool failed = fault;
  const auto deadline = expiresUs;
  std::uint32_t delays[kChannels]{};
  for (std::size_t i = 0; i < kChannels; ++i) delays[i] = selectedDelays[i];
  portEXIT_CRITICAL(&stateMux);
  if (!active || failed || stopRequested.load()) return;

  auto now = static_cast<std::uint64_t>(esp_timer_get_time());
  while (now < pulseBusyUntilUs && pulseBusyUntilUs - now <= 200) {
    delayMicroseconds(20);
    now = static_cast<std::uint64_t>(esp_timer_get_time());
  }
  if (now < pulseBusyUntilUs) {
    closeTest("previous one-shot not finished", true);
    return;
  }
  if (rxFrames || rxRearmErrors) {
    closeTest("unexpected GPIO27 RMT activity; AC may be present", true);
    return;
  }
  if (callbackDrops) {
    closeTest("reference queue overflow", true);
    return;
  }
  if (now >= deadline) {
    closeTest("time limit", false);
    return;
  }
  const std::uint64_t callbackLate = event.callbackUs >= event.expectedUs ?
      event.callbackUs - event.expectedUs : UINT64_MAX;
  const std::uint64_t periodError = lastReferenceUs && event.expectedUs > lastReferenceUs ?
      event.expectedUs - lastReferenceUs : hardware_pulse::kReferencePeriodUs;
  if (callbackLate > kMaximumCallbackLateUs ||
      periodError + kMaximumPeriodErrorUs < hardware_pulse::kReferencePeriodUs ||
      periodError > hardware_pulse::kReferencePeriodUs + kMaximumPeriodErrorUs) {
    portENTER_CRITICAL(&stateMux);
    ++stats.periodFaults;
    portEXIT_CRITICAL(&stateMux);
    closeTest("software reference late or invalid", true);
    return;
  }
  lastReferenceUs = event.expectedUs;
  const auto planned = hardware_pulse::plan(
      static_cast<std::uint32_t>(event.expectedUs), static_cast<std::uint32_t>(now), delays);
  if (!planned.valid) {
    portENTER_CRITICAL(&stateMux);
    ++stats.stale;
    portEXIT_CRITICAL(&stateMux);
    closeTest("stale or past-due reference", true);
    return;
  }

  const auto setupStart = static_cast<std::uint32_t>(now);
  forceAllLow();
  for (std::size_t i = 0; i < kChannels; ++i) {
    const std::uint32_t on = delays[i] ? planned.compareOnUs[i] : 1;
    const std::uint32_t off = delays[i] ? planned.compareOffUs[i] : 2;
    if (mcpwm_comparator_set_compare_value(highComparators[i], on) != ESP_OK ||
        mcpwm_comparator_set_compare_value(lowComparators[i], off) != ESP_OK) {
      closeTest("MCPWM comparator setup", true);
      return;
    }
  }
  const auto beforeStart = static_cast<std::uint64_t>(esp_timer_get_time());
  const auto finalPlan = hardware_pulse::plan(
      static_cast<std::uint32_t>(event.expectedUs), static_cast<std::uint32_t>(beforeStart), delays);
  if (!finalPlan.valid || beforeStart >= deadline || callbackDrops || stopRequested.load()) {
    portENTER_CRITICAL(&stateMux);
    ++stats.stale;
    portEXIT_CRITICAL(&stateMux);
    closeTest("reference expired during setup", true);
    return;
  }
  mcpwm_timer_sync_phase_config_t phase{};
  phase.sync_src = resetSync;
  phase.count_value = finalPlan.ageUs;
  phase.direction = MCPWM_TIMER_DIRECTION_UP;
  for (std::size_t i = 0; i < kChannels; ++i)
    if (mcpwm_timer_set_phase_on_sync(pulseTimers[i], &phase) != ESP_OK) {
      closeTest("MCPWM phase setup", true);
      return;
    }
  if (mcpwm_soft_sync_activate(resetSync) != ESP_OK) {
    closeTest("MCPWM sync setup", true);
    return;
  }
  // No driver TX queue is used. A frame older than the reference-age limit
  // cannot be submitted later from the software event queue.
  const auto commitUs = static_cast<std::uint64_t>(esp_timer_get_time());
  if (!hardware_pulse::plan(static_cast<std::uint32_t>(event.expectedUs),
                            static_cast<std::uint32_t>(commitUs), delays).valid ||
      commitUs >= deadline || callbackDrops || stopRequested.load()) {
    closeTest("reference expired before start", true);
    return;
  }
  for (std::size_t i = 0; i < kChannels; ++i)
    if (delays[i] && mcpwm_generator_set_force_level(generators[i], -1, true) != ESP_OK) {
      closeTest("MCPWM output release", true);
      return;
    }
  std::uint32_t latestFullAt = 0;
  for (std::size_t i = 0; i < kChannels; ++i) {
    if (!delays[i]) continue;
    const auto startUs = static_cast<std::uint64_t>(esp_timer_get_time());
    if (!hardware_pulse::plan(static_cast<std::uint32_t>(event.expectedUs),
                              static_cast<std::uint32_t>(startUs), delays).valid ||
        startUs >= deadline || callbackDrops || stopRequested.load() ||
        mcpwm_timer_start_stop(pulseTimers[i], MCPWM_TIMER_START_STOP_FULL) != ESP_OK) {
      closeTest("MCPWM one-shot start or stale reference", true);
      return;
    }
    const auto fullAt = delays[i] + hardware_pulse::kSafetyHighUs;
    if (fullAt > latestFullAt) latestFullAt = fullAt;
  }
  pulseBusyUntilUs = static_cast<std::uint64_t>(esp_timer_get_time()) +
                     latestFullAt - finalPlan.ageUs + 100;
  portENTER_CRITICAL(&stateMux);
  ++stats.armedFrames;
  if (callbackLate > stats.callbackLateMaxUs) stats.callbackLateMaxUs = callbackLate;
  const auto setupUs = static_cast<std::uint32_t>(esp_timer_get_time()) - setupStart;
  if (setupUs > stats.setupMaxUs) stats.setupMaxUs = setupUs;
  portEXIT_CRITICAL(&stateMux);
}

void pulseTask(void*) {
  Event event{};
  for (;;) {
    if (xQueueReceive(events, &event, pdMS_TO_TICKS(2)) == pdTRUE) {
      if (event.kind == Event::Kind::Stop) closeTest("operator OFF/DISABLE", false);
      else if (event.kind == Event::Kind::Start) {
        if (stopRequested.load()) {
          Serial.println("DENIED: stop requested; outputs LOW");
          continue;
        }
        closeTest("reset", false);
        if (static_cast<std::uint64_t>(esp_timer_get_time()) < pulseBusyUntilUs) {
          Serial.println("DENIED: prior one-shot still finishing; outputs LOW");
          continue;
        }
        bool periodsReady = true;
        for (std::size_t i = 0; i < kChannels; ++i) {
          const std::uint32_t fullAt = event.delays[i] ?
              event.delays[i] + hardware_pulse::kSafetyHighUs : kTimerPeriodUs - 1;
          if (mcpwm_timer_set_period(pulseTimers[i], fullAt) != ESP_OK) periodsReady = false;
        }
        if (!periodsReady) {
          closeTest("MCPWM period setup", true);
          continue;
        }
        portENTER_CRITICAL(&stateMux);
        stats = {};
        callbackDrops = 0;
        fault = false;
        lastReferenceUs = 0;
        expiresUs = static_cast<std::uint64_t>(esp_timer_get_time()) + event.seconds * 1000000ULL;
        for (std::size_t i = 0; i < kChannels; ++i) selectedDelays[i] = event.delays[i];
        running = true;
        portEXIT_CRITICAL(&stateMux);
        Serial.println("ARMED: software 100 Hz, one-shot MCPWM; AC MUST remain disconnected");
      } else processReference(event);
    }
    portENTER_CRITICAL(&stateMux);
    const bool active = running;
    const auto deadline = expiresUs;
    portEXIT_CRITICAL(&stateMux);
    const auto now = static_cast<std::uint64_t>(esp_timer_get_time());
    if (active && now >= deadline) closeTest("time limit", false);
    else if (active && lastReferenceUs && now - lastReferenceUs > kReferenceTimeoutUs)
      closeTest("reference timeout", true);
    else if (active && callbackDrops) closeTest("reference queue overflow", true);
    else if (active && (rxFrames || rxRearmErrors))
      closeTest("unexpected GPIO27 RMT activity; AC may be present", true);
  }
}

void printStatus() {
  Statistics copy{};
  bool active = false, failed = false;
  std::uint32_t delays[kChannels]{};
  std::uint64_t deadline = 0;
  portENTER_CRITICAL(&stateMux);
  copy = stats;
  copy.queueDrops = callbackDrops;
  active = running;
  failed = fault;
  deadline = expiresUs;
  for (std::size_t i = 0; i < kChannels; ++i) delays[i] = selectedDelays[i];
  portEXIT_CRITICAL(&stateMux);
  const auto now = static_cast<std::uint64_t>(esp_timer_get_time());
  const auto remaining = active && deadline > now ? (deadline - now + 999999) / 1000000 : 0;
  Serial.printf("STATUS hardware=%s rmt_rx=%s wifi_load=%s session=%s fault=%s remaining=%llu s delays=%lu/%lu/%lu us\n",
                hardwareReady ? "ready" : "fault", rxEnabled ? "active" : "fault",
                webReady ? "available" : "unavailable", active ? "active" : "locked",
                failed ? "yes" : "no", static_cast<unsigned long long>(remaining),
                static_cast<unsigned long>(delays[0]), static_cast<unsigned long>(delays[1]),
                static_cast<unsigned long>(delays[2]));
  Serial.printf("DIAG frames=%lu armed=%lu stale=%lu period_faults=%lu queue_drops=%lu callback_late_max=%lu us setup_max=%lu us output_faults=%lu rmt_frames=%lu rmt_rearm_errors=%lu\n",
                static_cast<unsigned long>(copy.frames), static_cast<unsigned long>(copy.armedFrames),
                static_cast<unsigned long>(copy.stale), static_cast<unsigned long>(copy.periodFaults),
                static_cast<unsigned long>(copy.queueDrops),
                static_cast<unsigned long>(copy.callbackLateMaxUs),
                static_cast<unsigned long>(copy.setupMaxUs),
                static_cast<unsigned long>(copy.outputFaults),
                static_cast<unsigned long>(rxFrames.load()),
                static_cast<unsigned long>(rxRearmErrors.load()));
  Serial.println("Target HIGH=100 us; hard limit=150 us; physical width/phase UNMEASURED; one-channel scope required");
}

void processCommand(const char* line) {
  if (!std::strcmp(line, "HELP")) {
    Serial.println("Commands: STATUS | TEST d1 d2 d3 seconds | DISABLE | OFF | HELP");
    Serial.println("d=0(OFF) or 3200..9700 us; seconds=1..10; TEST needs AC disconnected; no AC sync in this target");
    return;
  }
  if (!std::strcmp(line, "STATUS")) { printStatus(); return; }
  if (!std::strcmp(line, "DISABLE") || !std::strcmp(line, "OFF")) {
    stopRequested.store(true);
    Event stop{};
    stop.kind = Event::Kind::Stop;
    if (xQueueSendToFront(events, &stop, 0) != pdTRUE) {
      portENTER_CRITICAL(&stateMux);
      ++callbackDrops;
      portEXIT_CRITICAL(&stateMux);
    }
    return;
  }
  unsigned delays[3]{}, seconds = 0;
  char extra = 0;
  if (std::sscanf(line, "TEST %u %u %u %u %c", &delays[0], &delays[1],
                  &delays[2], &seconds, &extra) != 4 || seconds < 1 ||
      seconds > kTestMaximumSeconds || !hardwareReady || rxFrames || rxRearmErrors) {
    Serial.println("DENIED: invalid command or hardware fault; use HELP");
    return;
  }
  bool any = false;
  for (unsigned delay : delays) {
    if (delay && (delay < three_lamp::kMinPhysicalDelayUs ||
                  delay > hardware_pulse::kMaxDelayUs ||
                  delay + hardware_pulse::kSafetyHighUs >= kTimerPeriodUs)) {
      Serial.println("DENIED: delay outside safe window");
      return;
    }
    any = any || delay != 0;
  }
  if (!any) { Serial.println("DENIED: all channels OFF"); return; }
  portENTER_CRITICAL(&stateMux);
  const bool active = running;
  portEXIT_CRITICAL(&stateMux);
  if (active) { Serial.println("DENIED: DISABLE current test first"); return; }
  Event start{};
  start.kind = Event::Kind::Start;
  start.seconds = seconds;
  for (std::size_t i = 0; i < kChannels; ++i) start.delays[i] = delays[i];
  stopRequested.store(false);
  if (xQueueSendToFront(events, &start, 0) != pdTRUE) {
    stopRequested.store(true);
    Serial.println("DENIED: event queue busy; outputs remain LOW");
  }
}

void pollSerial() {
  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\n' || c == '\r') {
      if (lineLength) {
        lineBuffer[lineLength] = '\0';
        processCommand(lineBuffer);
        lineLength = 0;
      }
    } else if (lineLength + 1 < sizeof(lineBuffer)) lineBuffer[lineLength++] = c;
    else { lineLength = 0; Serial.println("DENIED: line too long"); }
  }
}

void setupWebLoad() {
#if HAS_LAB_WIFI
  if (WifiSecrets::kSsid[0] == '\0' || std::strlen(WifiSecrets::kPassword) < 8 ||
      std::strlen(WifiSecrets::kPassword) > 63 ||
      !WiFi.softAP(WifiSecrets::kSsid, WifiSecrets::kPassword)) return;
  loadServer.on("/load", HTTP_GET, [] {
    static char body[4096];
    std::memset(body, 'W', sizeof(body) - 1);
    body[sizeof(body) - 1] = '\0';
    loadServer.sendHeader("Cache-Control", "no-store");
    loadServer.send(200, "text/plain", body);
  });
  loadServer.begin();
  webReady = true;
  Serial.print("Wi-Fi load URL: http://");
  Serial.print(WiFi.softAPIP());
  Serial.println("/load (credentials hidden)");
#endif
}
}  // namespace

void setup() {
  Serial.begin(115200);
  for (int pin : BoardConfig::kTriacGateDriverOutputs) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
  Serial.println("HARDWARE PULSE TEST: all GPIO LOW; transformer must be unplugged");
  events = xQueueCreate(8, sizeof(Event));
  hardwareReady = events && installMcpwm() && installRmtRx();
  if (hardwareReady) {
    esp_timer_create_args_t timerArgs{};
    timerArgs.callback = onReference;
    timerArgs.name = "soft-100hz";
    hardwareReady = esp_timer_create(&timerArgs, &referenceTimer) == ESP_OK &&
                    xTaskCreatePinnedToCore(pulseTask, "mcpwm-pulse", 6144, nullptr,
                                            4, nullptr, 1) == pdPASS;
  }
  if (hardwareReady) {
    nextExpectedUs = static_cast<std::uint64_t>(esp_timer_get_time()) + kTimerPeriodUs;
    hardwareReady = esp_timer_start_periodic(referenceTimer, kTimerPeriodUs) == ESP_OK;
  }
  if (!hardwareReady) {
    releasePartialHardware();
    Serial.println("ERROR: MCPWM/RMT RX/reference setup failed; outputs locked LOW");
  }
  setupWebLoad();
  Serial.println("MCPWM 3 timers + 3 operators + 6 comparators; RMT RX GPIO27 allocated; type HELP");
}

void loop() {
  pollSerial();
  if (webReady) loadServer.handleClient();
  delay(1);
}
