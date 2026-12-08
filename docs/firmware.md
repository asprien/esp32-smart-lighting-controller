# Firmware design and build targets

[README](../README.md) · [Architecture](architecture.md) · [Test evidence](testing.md)

## Build matrix

The actual build configuration is [`platformio.ini`](../platformio.ini): PlatformIO `native` plus Espressif32 platform `8.0.0`, `esp32dev` board, Arduino framework, C++17, 115200 baud and LittleFS. No third-party `lib_deps` entry is declared; the firmware uses Arduino-ESP32/ESP-IDF facilities from the platform package. The default environment is `native`.

| Environment | Role | Physical gate status |
| --- | --- | --- |
| `native` | Host-side common code | No physical GPIO |
| `esp32dev` | General simulation build | `BoardConfig` gate lock false |
| `esp32dev_hardware_check` | Real inputs in general firmware | Gate lock false |
| `hardware_monitor` | Real LDR/H11AA1 with web | Gate lock false, LOW |
| `zero_cross_diagnostic`, `zero_cross_rmt_diagnostic` | Input diagnostics | Gate locked |
| `gate_timing_test` | AC-off software-reference GPIO test | Explicit short lab command only |
| `single_lamp_test` | RMT-qualified channel 1 lamp study | Explicit session, CH2/CH3 LOW |
| `three_lamp_test` | RMT-qualified independent three-lamp study | Explicit 120 s session |
| `final_hardware` | RMT, calibration, web and GPTimer candidate | Explicit 120 s session; **known CH2 endurance FAIL** |
| `hardware_pulse_test` | AC-off three-channel MCPWM study | Explicit 1–10 s TEST; **no physical PASS** |

The experiments remain separate translation units selected by `build_src_filter`; moving files without changing those filters would change build behavior. `BoardConfig::kEnablePhysicalGateOutputs=false` in the general firmware has not been lifted.

## RMT reference validation

`include/ZeroCrossRmtValidator.h` accepts one HIGH pulse with terminal LOW, checks HIGH duration 300–700 µs, checks period 9–11 ms, and invalidates on malformed, missing, early or failed capture. The received-frame ISR timestamps the completed RMT frame; subtracting HIGH width and the 1,500 µs idle interval estimates the rising reference. RMT completion, interrupt latency and the actual AC-zero-to-H11AA1 offset remain separate timing uncertainties. `ThreeLampPolicy.h` rejects a reference older than 3,000 µs, a target with under 200 µs lead, and an out-of-half-cycle pulse. The minimum candidate delay is therefore 3,200 µs.

![Report Figure 8: simplified control and authorization flowchart](images/control-flowchart.png)

## Timing implementations

The current `final_hardware` path uses three 1 MHz GPTimers. A scheduled ISR sets a gate HIGH and arms an OFF alarm; a later ISR drives LOW. The latest user-reported endurance run measured **software HIGH bounds 156–158 µs on CH2**, with `off_alarm_late=86 µs`, `gate_on_late=10 µs` and queue wait 532 µs. It closed all outputs LOW when the 150 µs threshold was exceeded. The root cause is consistent with delayed ISR service, but a simultaneous physical scope trace was not supplied; the exact physical HIGH duration in that run is unknown. ISR priority changes alone did not resolve it.

`hardware_pulse_test` evaluates a different end edge: three MCPWM 1 MHz one-shot timers/operators use separate HIGH and LOW comparator values 100 ticks apart, with a LOW action at the timer's 150-tick later FULL event. The hardware end does not depend on an OFF ISR. It uses a synthetic 100 Hz reference and keeps RMT RX allocated to exercise peripheral coexistence, with the transformer disconnected. It has not been incorporated into RMT-qualified `final_hardware` and requires physical acceptance. RMT TX was considered, but its transmit call queues work asynchronously; cancelling stale queued output needs additional handling. See [AC-off procedure](HARDWARE_PULSE_TEST.md) and [Espressif MCPWM](https://docs.espressif.com/projects/esp-idf/en/v5.3/esp32/api-reference/peripherals/mcpwm.html).

## Modes and calibration

The shared controller in `lib/lighting_core/` owns three independent channel states. OFF produces no trigger request; MANUAL maps a requested RMS percentage to the ideal phase-angle model; AUTO adapts command to relative LDR light and a target. `final_hardware` uses NVS-stored dark/bright raw ADC endpoints (`include/LdrCalibration.h`). The web panel labels ideal and physical telemetry separately. A requested high command may be limited by the 3,200 µs physical floor; the model cap is approximately 90.8% of source RMS and is **not a measured AC output**.

## Safety interlocks

- Startup puts GPIO25/26/23 LOW, all channels OFF and the session locked.
- General firmware's `kEnablePhysicalGateOutputs` remains `false`. `final_hardware` requires `ENABLE ALL 120`, valid RMT synchronization, ready web service and all channels OFF before it permits a maximum 120 s lab session.
- OFF cancels that channel's gate request; `DISABLE` closes all physical outputs and requires re-enablement. Loss of sync, 15 ms zero-cross timeout, malformed RMT pulse, capture/rearm/queue faults, stale or past-due scheduling and gate overrun also close the session.
- The 100 µs target and 150 µs software fault threshold are unchanged. A reported 156–158 µs software width demonstrates that **the current GPTimer ISR closure does not guarantee a physical 150 µs maximum**. The MCPWM fallback is not a tested final safety guarantee.
- Existing laboratory notes report fuses but not a currently installed switch. Confirm the physical installation before any AC work.

## Build and flash

From the repository root:

```bash
pio run -e native
pio run -e esp32dev
pio run -e esp32dev_hardware_check
pio run -e hardware_monitor
pio run -e final_hardware
pio run -e hardware_pulse_test
bash scripts/check_all.sh
```

For a future **authorized gate-locked monitor** upload only, the commands in the existing build system are:

```bash
cp include/WifiSecrets.example.h include/WifiSecrets.local.h
# Edit the local-only file privately to use a unique WPA2 passphrase.
bash scripts/prepare_web_assets.sh
pio run -e hardware_monitor -t upload
pio run -e hardware_monitor -t uploadfs
pio device monitor -b 115200
```

The local secrets header and generated `data/` directory are ignored. Without valid local Wi-Fi settings or a LittleFS image, web initialization fails. **These upload commands are documentation, not a record that publication preparation flashed a board.** `final_hardware` should not be presented as an accepted release while its endurance failure remains open. Do not use `hardware_pulse_test` with an energized transformer.
