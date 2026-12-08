#!/usr/bin/env bash
set -uo pipefail
cd "$(dirname "$0")/.."
mkdir -p .build
passed=0
failed=0
skipped=0

run_case() {
  local name="$1"
  shift
  local log=".build/check_all_${name}.log"
  printf 'RUN  %s\n' "$name"
  if "$@" >"$log" 2>&1; then
    printf 'PASS %s\n' "$name"
    passed=$((passed + 1))
    return 0
  else
    printf 'FAIL %s (ayrıntı: %s)\n' "$name" "$log"
    tail -40 "$log"
    failed=$((failed + 1))
    return 1
  fi
}

run_case check_local bash scripts/check_local.sh
run_case check_stage2 bash scripts/check_stage2.sh
run_case check_firmware bash scripts/check_firmware.sh
run_case check_web bash scripts/check_web.sh
if run_case reliability_compile g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -Ilib/lighting_core -Iinclude \
  lib/lighting_core/LightingCore.cpp lib/lighting_core/FirmwareController.cpp \
  lib/lighting_core/GateScheduler.cpp lib/lighting_core/ControlService.cpp \
  tests/test_reliability.cpp -o .build/test_reliability; then
  run_case reliability_scenarios .build/test_reliability
fi
if run_case hardware_regression_compile g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -Ilib/lighting_core -Iinclude \
  lib/lighting_core/LightingCore.cpp lib/lighting_core/FirmwareController.cpp \
  lib/lighting_core/GateScheduler.cpp lib/lighting_core/ControlService.cpp \
  tests/test_hardware_integration.cpp -o .build/test_hardware_integration; then
  run_case hardware_regression .build/test_hardware_integration
fi
if run_case gate_timing_plan_compile g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -Ilib/lighting_core -Iinclude \
  lib/lighting_core/LightingCore.cpp lib/lighting_core/FirmwareController.cpp \
  tests/test_gate_timing_plan.cpp -o .build/test_gate_timing_plan; then
  run_case gate_timing_plan .build/test_gate_timing_plan
fi
if run_case single_lamp_policy_compile g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -Ilib/lighting_core -Iinclude \
  lib/lighting_core/LightingCore.cpp lib/lighting_core/FirmwareController.cpp \
  tests/test_single_lamp_policy.cpp -o .build/test_single_lamp_policy; then
  run_case single_lamp_policy .build/test_single_lamp_policy
fi
if run_case three_lamp_policy_compile g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -Ilib/lighting_core -Iinclude \
  lib/lighting_core/LightingCore.cpp lib/lighting_core/FirmwareController.cpp \
  lib/lighting_core/GateScheduler.cpp lib/lighting_core/ControlService.cpp \
  tests/test_three_lamp_policy.cpp -o .build/test_three_lamp_policy; then
  run_case three_lamp_policy .build/test_three_lamp_policy
fi
if run_case final_hardware_policy_compile g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -Ilib/lighting_core -Iinclude \
  lib/lighting_core/LightingCore.cpp lib/lighting_core/FirmwareController.cpp \
  lib/lighting_core/GateScheduler.cpp lib/lighting_core/ControlService.cpp \
  tests/test_final_hardware.cpp -o .build/test_final_hardware; then
  run_case final_hardware_policy .build/test_final_hardware
fi
if run_case hardware_pulse_plan_compile g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -Ilib/lighting_core -Iinclude tests/test_hardware_pulse_plan.cpp \
  -o .build/test_hardware_pulse_plan; then
  run_case hardware_pulse_plan .build/test_hardware_pulse_plan
fi
if run_case zero_cross_filter_compile g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -Iinclude tests/test_zero_cross_filter.cpp -o .build/test_zero_cross_filter; then
  run_case zero_cross_filter .build/test_zero_cross_filter
fi
if run_case zero_cross_pulse_compile g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -Iinclude tests/test_zero_cross_pulse_validator.cpp -o .build/test_zero_cross_pulse_validator; then
  run_case zero_cross_pulse .build/test_zero_cross_pulse_validator
fi
if run_case zero_cross_rmt_compile g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -Iinclude tests/test_zero_cross_rmt_validator.cpp -o .build/test_zero_cross_rmt_validator; then
  run_case zero_cross_rmt .build/test_zero_cross_rmt_validator
fi
if run_case reference_compile g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -Ilib/lighting_core lib/lighting_core/LightingCore.cpp \
  lib/lighting_core/FirmwareController.cpp tests/reference_values.cpp \
  -o .build/reference_values; then
  run_case math_compare python3 tests/check_math.py
fi
if command -v matlab >/dev/null 2>&1; then
  # MATLAB's plotting code rewrites a tracked PNG. Preserve the caller's copy.
  matlab_backup="$(mktemp -d .build/matlab_results_XXXXXX)"
  cp -a simulations/simulink/sonuclar/. "$matlab_backup/"
  run_case simulink_matlab timeout 240s matlab -batch \
    "addpath('simulations/simulink'); test_model()"
  cp -a "$matlab_backup/." simulations/simulink/sonuclar/
  rm -rf "$matlab_backup"
else
  printf 'SKIP simulink_matlab (MATLAB kurulu değil)\n'
  skipped=$((skipped + 1))
fi
run_case pio_native pio run -e native
run_case pio_esp32dev pio run -e esp32dev
run_case pio_hardware_check pio run -e esp32dev_hardware_check
run_case pio_hardware_monitor pio run -e hardware_monitor
run_case pio_gate_timing_test pio run -e gate_timing_test
run_case pio_single_lamp_test pio run -e single_lamp_test
run_case pio_three_lamp_test pio run -e three_lamp_test
run_case pio_final_hardware pio run -e final_hardware
run_case pio_hardware_pulse_test pio run -e hardware_pulse_test
run_case pio_zero_cross_diagnostic pio run -e zero_cross_diagnostic
run_case pio_zero_cross_rmt_diagnostic pio run -e zero_cross_rmt_diagnostic
printf '\nSONUÇ: %d PASS, %d FAIL, %d SKIP\n' "$passed" "$failed" "$skipped"
(( failed == 0 ))
