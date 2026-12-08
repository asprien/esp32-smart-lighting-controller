#pragma once

#include "FirmwareController.h"

#include <cstddef>

namespace lighting {

// -1 means unchanged. All supplied fields are validated before any mutation.
struct ChannelCommand {
  int mode = -1;
  int manualPercent = -1;
  int targetPercent = -1;
};

struct PhysicalGateLimit {
  std::uint32_t minimumDelayUs;
  double maxIdealRmsPercent;
};

struct PhysicalTelemetry {
  int ldrAdcRaw[kChannelCount]{};
  int ldrAdcDark[kChannelCount]{};
  int ldrAdcBright[kChannelCount]{};
  bool ldrCalibrated[kChannelCount]{};
};

class ControlService {
 public:
  explicit ControlService(FirmwareController& controller) : controller_(controller) {}
  bool apply(int channelOneBased, const ChannelCommand& command);
  // Returns false if the buffer is too small. No dynamic allocation is needed.
  bool statusJson(char* buffer, std::size_t capacity, bool synchronized,
                  bool physicalGateEnabled, const PhysicalGateLimit* gateLimit = nullptr,
                  const PhysicalTelemetry* telemetry = nullptr) const;

 private:
  FirmwareController& controller_;
};

}  // namespace lighting
