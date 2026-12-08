#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .build
g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -Ilib/lighting_core -Iinclude \
  lib/lighting_core/LightingCore.cpp \
  lib/lighting_core/FirmwareController.cpp \
  lib/lighting_core/GateScheduler.cpp \
  tests/test_firmware.cpp -o .build/test_firmware
.build/test_firmware
