#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .build
g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -fPIC -shared \
  -Ilib/lighting_core \
  lib/lighting_core/LightingCore.cpp \
  lib/lighting_core/FirmwareController.cpp \
  lib/lighting_core/GateScheduler.cpp \
  lib/lighting_core/ControlService.cpp \
  web/mock_bridge.cpp -o .build/liblighting_mock.so
