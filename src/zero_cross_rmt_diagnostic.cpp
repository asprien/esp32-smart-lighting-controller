#include "BoardConfig.h"
#include "ZeroCrossRmtValidator.h"

#include <Arduino.h>
#include <cstring>
#include <driver/gpio.h>
#include <driver/rmt_rx.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

static_assert(!BoardConfig::kEnablePhysicalGateOutputs,
              "RMT diagnostic must keep the main physical gate lock closed");
static_assert(BoardConfig::kZeroCrossInput == 27);
static_assert(BoardConfig::kTriacGateDriverOutputs[0] == 25 &&
              BoardConfig::kTriacGateDriverOutputs[1] == 26 &&
              BoardConfig::kTriacGateDriverOutputs[2] == 23);

namespace {
constexpr std::size_t kRxSymbols = 64;
constexpr std::size_t kCopiedSymbols = 8;
constexpr std::uint32_t kResolutionHz = 1000000;

struct CapturedFrame {
  std::uint32_t doneUs = 0;
  std::uint16_t count = 0;
  bool last = false;
  bool terminalLow = false;
  bool truncated = false;
  rmt_symbol_word_t symbols[kCopiedSymbols]{};
};

rmt_channel_handle_t rxChannel = nullptr;
rmt_symbol_word_t rxBuffer[kRxSymbols]{};
rmt_receive_config_t receiveConfig{};
QueueHandle_t frameQueue = nullptr;
volatile std::uint32_t isrFrames = 0;
volatile std::uint32_t queueDrops = 0;
volatile std::uint32_t rearmErrors = 0;
std::uint32_t seenQueueDrops = 0;
std::uint32_t seenRearmErrors = 0;
zero_cross::RmtValidator validator;
CapturedFrame lastFrame{};
bool setupReady = false;
char command[24]{};
std::size_t commandLength = 0;

bool IRAM_ATTR onRmtDone(rmt_channel_handle_t channel,
                         const rmt_rx_done_event_data_t* event, void*) {
  CapturedFrame frame{};
  frame.doneUs = micros();
  frame.count = static_cast<std::uint16_t>(event->num_symbols);
  frame.last = event->flags.is_last;
  frame.terminalLow = gpio_get_level(static_cast<gpio_num_t>(BoardConfig::kZeroCrossInput)) == 0;
  frame.truncated = event->num_symbols > kCopiedSymbols;
  const std::size_t copyCount = frame.truncated ? kCopiedSymbols : event->num_symbols;
  for (std::size_t i = 0; i < copyCount; ++i)
    frame.symbols[i] = event->received_symbols[i];
  isrFrames = isrFrames + 1;
  BaseType_t taskWoken = pdFALSE;
  if (xQueueSendFromISR(frameQueue, &frame, &taskWoken) != pdTRUE)
    queueDrops = queueDrops + 1;
  // The frame was copied before rearming. A 1.5 ms LOW idle leaves about
  // 8 ms until the next H11AA1 pulse, including during STATUS printing.
  if (rmt_receive(channel, rxBuffer, sizeof(rxBuffer), &receiveConfig) != ESP_OK)
    rearmErrors = rearmErrors + 1;
  return taskWoken == pdTRUE;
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

void processFrames() {
  if (!setupReady) return;
  if (queueDrops != seenQueueDrops || rearmErrors != seenRearmErrors) {
    seenQueueDrops = queueDrops;
    seenRearmErrors = rearmErrors;
    validator.onCaptureFault();
  }
  CapturedFrame frame;
  while (xQueueReceive(frameQueue, &frame, 0) == pdTRUE) {
    lastFrame = frame;
    zero_cross::RmtSegment segments[kCopiedSymbols * 2]{};
    std::size_t segmentCount = 0;
    if (!frame.truncated) {
      for (std::size_t i = 0; i < frame.count; ++i) {
        const auto& symbol = frame.symbols[i];
        if (symbol.duration0)
          segments[segmentCount++] = {symbol.duration0, symbol.level0 != 0};
        if (symbol.duration1)
          segments[segmentCount++] = {symbol.duration1, symbol.level1 != 0};
      }
    }
    validator.onFrame(frame.doneUs, segments, segmentCount,
                      frame.last && !frame.truncated, frame.terminalLow);
  }
  validator.onTick(micros());
}

void printStatus() {
  processFrames();
  const std::uint32_t nowUs = micros();
  Serial.printf("RMT GPIO27 RX 1MHz glitch<%luus idle=%luus; receiver=%s; gate LOCKED; GPIO25/26/23 LOW\n",
                static_cast<unsigned long>(zero_cross::RmtValidator::kGlitchFilterUs),
                static_cast<unsigned long>(zero_cross::RmtValidator::kIdleUs),
                setupReady ? "ready" : "FAULT");
  Serial.printf("RMT raw_done=%lu queued=%lu queue_drops=%lu rearm_errors=%lu captured_frames=%lu segments=%lu\n",
                static_cast<unsigned long>(isrFrames),
                frameQueue ? static_cast<unsigned long>(uxQueueMessagesWaiting(frameQueue)) : 0UL,
                static_cast<unsigned long>(queueDrops),
                static_cast<unsigned long>(rearmErrors),
                static_cast<unsigned long>(validator.frames()),
                static_cast<unsigned long>(validator.segments()));
  Serial.printf("RMT shape_verified=%lu references=%lu malformed=%lu width_rejects=%lu early=%lu gaps=%lu timeouts=%lu capture_faults=%lu\n",
                static_cast<unsigned long>(validator.shapeVerified()),
                static_cast<unsigned long>(validator.references()),
                static_cast<unsigned long>(validator.malformed()),
                static_cast<unsigned long>(validator.widthRejects()),
                static_cast<unsigned long>(validator.early()),
                static_cast<unsigned long>(validator.gaps()),
                static_cast<unsigned long>(validator.timeouts()),
                static_cast<unsigned long>(validator.captureFaults()));
  printPeriods("RMT HIGH widths", validator.widths());
  printPeriods("RMT trailing LOW", validator.trailingLows());
  printPeriods("RMT estimated periods", validator.periods());
  Serial.printf("RMT valid_streak=%u qualified_sync=%s age=%lu us (diagnostic only; rise estimate includes ISR latency)\n",
                static_cast<unsigned>(validator.validStreak()),
                validator.qualifiedSync(nowUs) ? "valid" : "invalid",
                static_cast<unsigned long>(validator.referenceAge(nowUs)));
  Serial.printf("RMT last_frame symbols=%u last=%u terminal_low=%u truncated=%u first=%u:%u/%u:%u second=%u:%u/%u:%u\n",
                static_cast<unsigned>(lastFrame.count), lastFrame.last,
                lastFrame.terminalLow, lastFrame.truncated,
                lastFrame.symbols[0].level0, lastFrame.symbols[0].duration0,
                lastFrame.symbols[0].level1, lastFrame.symbols[0].duration1,
                lastFrame.symbols[1].level0, lastFrame.symbols[1].duration0,
                lastFrame.symbols[1].level1, lastFrame.symbols[1].duration1);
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
  frameQueue = xQueueCreate(32, sizeof(CapturedFrame));
  if (!frameQueue) {
    validator.onCaptureFault();
    Serial.println("ERROR: RMT frame queue unavailable");
    return;
  }
  rmt_rx_channel_config_t config{};
  config.gpio_num = static_cast<gpio_num_t>(BoardConfig::kZeroCrossInput);
  config.clk_src = RMT_CLK_SRC_APB;
  config.resolution_hz = kResolutionHz;
  config.mem_block_symbols = kRxSymbols;
  if (rmt_new_rx_channel(&config, &rxChannel) != ESP_OK) {
    validator.onCaptureFault();
    Serial.println("ERROR: RMT RX channel unavailable");
    return;
  }
  rmt_rx_event_callbacks_t callbacks{};
  callbacks.on_recv_done = onRmtDone;
  receiveConfig.signal_range_min_ns = zero_cross::RmtValidator::kGlitchFilterUs * 1000;
  receiveConfig.signal_range_max_ns = zero_cross::RmtValidator::kIdleUs * 1000;
  if (rmt_rx_register_event_callbacks(rxChannel, &callbacks, nullptr) != ESP_OK ||
      rmt_enable(rxChannel) != ESP_OK ||
      rmt_receive(rxChannel, rxBuffer, sizeof(rxBuffer), &receiveConfig) != ESP_OK) {
    validator.onCaptureFault();
    Serial.println("ERROR: RMT RX initialization failed");
    return;
  }
  setupReady = true;
  Serial.println("RMT ZERO CROSS DIAGNOSTIC ready; GPIO25/26/23 LOW; type STATUS");
}

void loop() {
  processFrames();
  for (int pin : BoardConfig::kTriacGateDriverOutputs) digitalWrite(pin, LOW);
  pollSerial();
  delay(1);
}
