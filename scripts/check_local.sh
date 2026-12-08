#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .build
printf 'C++ temel birim testleri kontrol ediliyor...\n'
g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -Ilib/lighting_core -Iinclude \
  lib/lighting_core/LightingCore.cpp tests/test_core.cpp \
  -o .build/test_core
.build/test_core
printf '\nPlatformIO olmadan bilgisayar ornegi derleniyor ve calistiriliyor...\n'
g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -Ilib/lighting_core -Iinclude \
  lib/lighting_core/LightingCore.cpp \
  lib/lighting_core/FirmwareController.cpp \
  lib/lighting_core/GateScheduler.cpp src/main.cpp \
  -o .build/native_demo
.build/native_demo
printf '\nAsama 1 yerel testleri: BASARILI\n'
