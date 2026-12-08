#pragma once

#ifdef ARDUINO
#include "FirmwareController.h"
#include "ControlService.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// Called by the HTTP task after a validated command, while controllerMutex is held.
bool startWebPanel(lighting::FirmwareController& controller, SemaphoreHandle_t controllerMutex,
                   const bool* synchronizedFlag, bool physicalGateEnabled,
                   void (*afterCommand)(int channel, bool off),
                   bool (*physicalGateStatus)() = nullptr,
                   void (*physicalTelemetry)(lighting::PhysicalTelemetry&) = nullptr);
#endif
