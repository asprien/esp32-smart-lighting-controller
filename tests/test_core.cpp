#include "LightingCore.h"

#include <cassert>
#include <cmath>
#include <cstdio>

int main() {
  lighting::LightingCore core;
  assert(core.getChannel(3) == nullptr);
  assert(!core.setMode(3, lighting::Mode::Manual));
  for (std::size_t i = 0; i < lighting::kChannelCount; ++i) {
    assert(core.getChannel(i)->mode == lighting::Mode::Off);
  }
  assert(core.setMode(0, lighting::Mode::Manual));
  assert(core.setManualCommandPercent(0, 180));
  assert(core.getChannel(0)->manualCommandPercent == 100);
  assert(core.setRelativeLightPercent(1, -8));
  assert(core.getChannel(1)->relativeLightPercent == 0);
  assert(core.getChannel(1)->mode == lighting::Mode::Off);
  assert(core.getChannel(2)->mode == lighting::Mode::Off);

  assert(lighting::angleToDelayUs(0) == 0);
  assert(lighting::angleToDelayUs(90) == 5000);
  assert(lighting::angleToDelayUs(180) == 10000);
  assert(lighting::angleToDelayUs(30) == 1667);
  assert(lighting::angleToDelayUs(90, 60) == 4167);

  assert(std::fabs(lighting::idealLoadRms(24.0, 0) - 24.0) < 0.0001);
  assert(std::fabs(lighting::idealLoadRms(24.0, 90) - 16.9705627485) < 0.0001);
  assert(lighting::idealLoadRms(24.0, 180) < 0.0001);
  std::puts("Temel birim testleri: BASARILI");
  return 0;
}
