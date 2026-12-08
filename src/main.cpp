#include "BoardConfig.h"
#include "FirmwareController.h"
#include "GateScheduler.h"
#include "MockSensors.h"

#ifdef ARDUINO
#include <Arduino.h>
#include "WebPanel.h"

namespace {
lighting::FirmwareController controller;
SemaphoreHandle_t controllerMutex = nullptr;
bool syncStatus = false;

void holdPhysicalGatesLow() {
  for (int pin : BoardConfig::kTriacGateDriverOutputs) {
    if (pin < 0) continue;
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
}
}

#if !PROJECT_SIMULATION
#include <driver/gpio.h>

#if PROJECT_HARDWARE_MONITOR
static_assert(!BoardConfig::kEnablePhysicalGateOutputs, "hardware_monitor must keep gates locked");
#endif

namespace {
hw_timer_t* gateTimers[lighting::kChannelCount]{};
int gatePins[lighting::kChannelCount]{};
portMUX_TYPE gateMux = portMUX_INITIALIZER_UNLOCKED;
volatile bool gateArmed[lighting::kChannelCount]{};
volatile bool gateHigh[lighting::kChannelCount]{};
volatile bool gateAllowed[lighting::kChannelCount]{};
volatile std::uint32_t gateDelay[lighting::kChannelCount]{};
volatile std::uint32_t lastCrossUs = 0;
volatile bool crossSeen = false;
volatile bool crossSynchronized = false;
bool hardwareReady = false;
bool gateHardwareReady = false;

// All callers hold gateMux. Stopping the one-shot timer invalidates a pending
// alarm before another half-cycle can arm the same channel.
void IRAM_ATTR closeGate(std::size_t channel) {
  const bool wasActive = gateArmed[channel] || gateHigh[channel];
  gateArmed[channel] = false;
  gateHigh[channel] = false;
  gpio_set_level(static_cast<gpio_num_t>(gatePins[channel]), 0);
  if (wasActive && gateTimers[channel]) timerStop(gateTimers[channel]);
}

void IRAM_ATTR gateTimerIsr(void* arg) {
  const std::size_t channel = reinterpret_cast<std::uintptr_t>(arg) - 1U;
  portENTER_CRITICAL_ISR(&gateMux);
  if (BoardConfig::kEnablePhysicalGateOutputs && gateArmed[channel] &&
      gateAllowed[channel] && crossSynchronized && micros() - lastCrossUs <= 15000) {
    if (!gateHigh[channel]) {
      gateHigh[channel] = true;
      gpio_set_level(static_cast<gpio_num_t>(gatePins[channel]), 1);
      timerAlarm(gateTimers[channel], timerRead(gateTimers[channel]) + BoardConfig::kGatePulseWidthUs, false, 0);
    } else {
      closeGate(channel);
    }
  } else {
    closeGate(channel);
  }
  portEXIT_CRITICAL_ISR(&gateMux);
}

void IRAM_ATTR zeroCrossIsr() {
  const std::uint32_t now = micros();
  portENTER_CRITICAL_ISR(&gateMux);
  const std::uint32_t interval = now - lastCrossUs;
  if (crossSeen && interval < 8000) {
    portEXIT_CRITICAL_ISR(&gateMux);
    return;
  }
  const bool valid = crossSeen && interval <= 12000;
  crossSeen = true;
  crossSynchronized = valid;
  lastCrossUs = now;
  if (!gateHardwareReady) {
    portEXIT_CRITICAL_ISR(&gateMux);
    return;
  }
  for (std::size_t i = 0; i < lighting::kChannelCount; ++i) {
    closeGate(i);
    if (BoardConfig::kEnablePhysicalGateOutputs && valid && gateAllowed[i] &&
        gateDelay[i] + BoardConfig::kGatePulseWidthUs < 10000) {
      gateArmed[i] = true;
      timerWrite(gateTimers[i], 0);
      if (gateDelay[i] == 0) {
        gateHigh[i] = true;
        gpio_set_level(static_cast<gpio_num_t>(gatePins[i]), 1);
        timerAlarm(gateTimers[i], BoardConfig::kGatePulseWidthUs, false, 0);
      } else {
        timerAlarm(gateTimers[i], gateDelay[i], false, 0);
      }
      timerStart(gateTimers[i]);
    }
  }
  portEXIT_CRITICAL_ISR(&gateMux);
}

bool configureHardware() {
  if (BoardConfig::kZeroCrossInput < 0) return false;
  for (std::size_t i = 0; i < lighting::kChannelCount; ++i) {
    if (BoardConfig::kLdrInputs[i] < 0 || BoardConfig::kTriacGateDriverOutputs[i] < 0) return false;
  }
  for (std::size_t i = 0; i < lighting::kChannelCount; ++i) {
    gatePins[i] = BoardConfig::kTriacGateDriverOutputs[i];
    pinMode(BoardConfig::kLdrInputs[i], INPUT);
  }
  if (BoardConfig::kEnablePhysicalGateOutputs) {
    for (std::size_t i = 0; i < lighting::kChannelCount; ++i) {
      gateTimers[i] = timerBegin(1000000);
      if (!gateTimers[i]) return false;
      timerAttachInterruptArg(gateTimers[i], gateTimerIsr, reinterpret_cast<void*>(i + 1U));
      timerStop(gateTimers[i]);
    }
    gateHardwareReady = true;
  }
  pinMode(BoardConfig::kZeroCrossInput, INPUT);
  attachInterrupt(digitalPinToInterrupt(BoardConfig::kZeroCrossInput), zeroCrossIsr, RISING);
  return true;
}

float readLight(std::size_t channel) {
  const int raw = analogRead(BoardConfig::kLdrInputs[channel]);
  const int span = BoardConfig::kAdcBright[channel] - BoardConfig::kAdcDark[channel];
  if (span == 0) return 0.0f;
  const float normalized = static_cast<float>(raw - BoardConfig::kAdcDark[channel]) / span;
  return constrain(normalized, 0.0f, 1.0f);
}

void publishTiming() {
  if (!gateHardwareReady) return;
  portENTER_CRITICAL(&gateMux);
  for (std::size_t i = 0; i < lighting::kChannelCount; ++i) {
    const auto* out = controller.output(i);
    gateDelay[i] = out->triggerDelayUs;
    gateAllowed[i] = BoardConfig::kEnablePhysicalGateOutputs &&
                     controller.core().getChannel(i)->mode != lighting::Mode::Off &&
                     out->rmsCommand > 0.0f && out->triggerDelayUs + BoardConfig::kGatePulseWidthUs < 10000;
    if (!gateAllowed[i]) {
      closeGate(i);
    }
  }
  portEXIT_CRITICAL(&gateMux);
}

void checkCrossTimeout() {
  portENTER_CRITICAL(&gateMux);
  if (crossSeen && micros() - lastCrossUs > 15000) {
    crossSynchronized = false;
    if (gateHardwareReady)
      for (std::size_t i = 0; i < lighting::kChannelCount; ++i) closeGate(i);
  }
  portEXIT_CRITICAL(&gateMux);
}

bool readSyncStatus() {
  portENTER_CRITICAL(&gateMux);
  const bool synchronized = crossSynchronized && micros() - lastCrossUs <= 15000;
  portEXIT_CRITICAL(&gateMux);
  return synchronized;
}

void afterWebCommand(int, bool) {
  if (hardwareReady) publishTiming();
}
}  // namespace

void setup() {
  holdPhysicalGatesLow();
  hardwareReady = configureHardware();
  Serial.begin(115200);
  controllerMutex = xSemaphoreCreateMutex();
  Serial.println(hardwareReady ? "Real inputs configured; physical gates locked LOW" :
                                 "Hardware inputs unavailable; physical gates locked LOW");
  if (controllerMutex) startWebPanel(controller, controllerMutex, &syncStatus,
                                     gateHardwareReady && BoardConfig::kEnablePhysicalGateOutputs, afterWebCommand);
}

void loop() {
  if (!controllerMutex) return;
  static std::uint32_t lastUpdateMs = millis();
  const std::uint32_t now = millis();
  if (now - lastUpdateMs >= 10) {
    const float elapsed = (now - lastUpdateMs) / 1000.0f;
    lastUpdateMs = now;
    xSemaphoreTake(controllerMutex, portMAX_DELAY);
    if (hardwareReady) {
      for (std::size_t i = 0; i < lighting::kChannelCount; ++i) controller.setRelativeLight(i, readLight(i));
    }
    controller.update(elapsed);
    if (hardwareReady) publishTiming();
    syncStatus = hardwareReady && readSyncStatus();
    xSemaphoreGive(controllerMutex);
  }
  if (hardwareReady) checkCrossTimeout();
}

#else
namespace {
lighting::GateScheduler virtualGates;
void afterWebCommand(int channel, bool off) {
  if (off) virtualGates.cancel(static_cast<std::size_t>(channel - 1));
}
}
void setup() {
  holdPhysicalGatesLow();
  Serial.begin(115200);
  controllerMutex = xSemaphoreCreateMutex();
  Serial.println("Three-zone MOCK mode; gate GPIOs disabled");
  if (controllerMutex) startWebPanel(controller, controllerMutex, &syncStatus, false, afterWebCommand);
}
void loop() {
  if (!controllerMutex) return;
  static std::uint32_t lastUpdateMs = millis();
  static std::uint32_t lastVirtualCrossUs = micros();
  const std::uint32_t nowUs = micros();
  xSemaphoreTake(controllerMutex, portMAX_DELAY);
  if (nowUs - lastVirtualCrossUs >= 10000) {
    lastVirtualCrossUs += 10000;
    virtualGates.onZeroCross(lastVirtualCrossUs, controller);
  }
  const std::uint32_t now = millis();
  if (now - lastUpdateMs >= 10) {
    const float elapsed = (now - lastUpdateMs) / 1000.0f;
    lastUpdateMs = now;
    const float seconds = now / 1000.0f;
    for (std::size_t i = 0; i < lighting::kChannelCount; ++i) {
      controller.setRelativeLight(i, lighting::mockRelativeLight(i, seconds));
    }
    controller.update(elapsed);
  }
  virtualGates.update(micros());
  syncStatus = virtualGates.synchronized();
  xSemaphoreGive(controllerMutex);
}
#endif

#else
#include <cstdio>
int main() {
  lighting::FirmwareController controller;
  lighting::GateScheduler gates;
  controller.update(0.01f);
  gates.onZeroCross(10000, controller);
  gates.onZeroCross(20000, controller);
  std::puts("Three-zone MOCK firmware: all channels OFF; no physical outputs.");
  return 0;
}
#endif
