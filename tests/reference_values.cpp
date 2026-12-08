#include "FirmwareController.h"
#include "LightingCore.h"

#include <cstdio>
#include <initializer_list>

int main() {
  for (int angle : {30, 60, 90, 120, 150}) {
    const double rms = lighting::idealLoadRms(24.0, angle);
    const float recoveredAngle = lighting::angleForRmsCommand(static_cast<float>(rms / 24.0));
    std::printf("%d,%.9f,%.6f,%u\n", angle, rms, recoveredAngle,
                lighting::angleToDelayUs(angle));
  }
}
