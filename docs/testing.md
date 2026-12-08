# Test evidence and acceptance boundary

[README](../README.md) · [Firmware](firmware.md) · [MCPWM AC-off procedure](HARDWARE_PULSE_TEST.md)

## Evidence categories

| Category | What it establishes | What it does not establish |
| --- | --- | --- |
| Native/web/PlatformIO PASS | Source compiles, algorithms and mocked interactions meet coded expectations | Physical pulse width, AC phase, lamp voltage/power |
| User-reported laboratory observation | The tested fixture behaved as described at that time | Reproducibility on all boards or long-term qualification |
| Oscilloscope capture | A particular probed waveform and instrument reading | Unprobed channels or simultaneous AC-zero phase unless captured together |
| Ideal MATLAB/Python/Simulink model | Mathematics under an ideal resistive-load assumption | Measured lamp efficiency, energy use, brightness or RMS |

The original academic report remains **outside Git**. The numerical RMT set below is a report snapshot, not output recreated by the automated suite. Stage-specific `docs/*.md` notes may describe earlier incomplete states; this page represents the later user-provided evidence and the report's current publication baseline.

## Zero-cross and RMT results

| Metric | Final academic report |
| --- | ---: |
| Frames received / validated | 3,541 / 3,540 |
| Mean half-cycle period | 10,008.8 µs |
| Minimum / maximum period | 9,874 / 10,179 µs |
| Mean HIGH duration | 513.9 µs |
| Minimum / maximum HIGH | 485 / 549 µs |
| Format errors | 1 |
| Queue drops / timeouts | 0 / 0 |
| Maximum queue lag in that report | 822 µs |

The report results came from a specific physical run. Other historical sessions had different pulse-width ranges. The RMT validator in `include/ZeroCrossRmtValidator.h` checks pulse shape, 300–700 µs HIGH width, 9–11 ms period, terminal LOW and capture health. These data support successful synchronization in the observed run, but **do not measure the H11AA1 reference's offset from the actual AC zero**. Early GPIO CHANGE-based diagnostics saw extra edges near the slow falling edge; the electrical source of ringing is not resolved.

![Report Figure 10: approximately 100 Hz H11AA1 pulse capture](images/zero-cross-oscilloscope.png)

## Gate, control and lamp observations

| Item | Result and provenance |
| --- | --- |
| H11AA1 oscilloscope | Approximately 470 µs HIGH; separate earlier single-channel scope observation |
| AC-off GPIO25 gate scope | Approximately 107 µs HIGH at approximately 3.32 V; earlier development test with artificial reference, not an energized-lamp timing measurement |
| Gate timing test | User reported 15/15 angle/channel combinations and 2,970 pulses without missed pulses in an earlier AC-off test |
| Single-lamp MANUAL | User reported proper brightness response, no visible flicker and 3,191 pulses in that session |
| Three-lamp MANUAL/AUTO | User reported physical MANUAL operation and AUTO response by observation; no calibrated brightness result |
| Safe shutdown | User reported DISABLE/end LOW and locked behavior |
| `final_hardware` endurance | **FAIL**: CH2 software HIGH bound 156–158 µs vs 150 µs threshold; `off_alarm_late=86 µs`, `gate_on_late=10 µs`, `queue_wait_last=532 µs`; three GPIOs driven LOW and re-enable required |
| MCPWM AC-off target | Source/build/native plan only. Three-channel 100 µs physical width, fallback, coexistence and Wi-Fi-loaded endurance **unmeasured** |

![Report Figure 12: GPIO25 gate pulse from the AC-off development test](images/gpio-trigger-pulse.png)
The 156–158 µs value is a **software-derived HIGH bound**, not a direct simultaneous scope measurement of CH2 in the failed endurance session. It is enough to fail the programmed limit and close the session; actual pin waveform and root latency distribution still require physical capture. Earlier reported per-channel maxima of 112/100/113 µs were from a different session and do not cancel this failure.

![Report Figure 14: observed lamp operation; original report image notes clarity enhancement](images/lamp-operation.png)

## Automated checks

Run `bash scripts/check_all.sh` from repository root. It executes local core, HTTP/web and reliability checks; compiles/runs native policy, RMT validator and pulse-plan tests; optionally runs MATLAB/Simulink when installed; and builds `native`, `esp32dev`, `esp32dev_hardware_check`, `hardware_monitor`, `gate_timing_test`, `single_lamp_test`, `three_lamp_test`, `final_hardware`, `hardware_pulse_test`, `zero_cross_diagnostic` and `zero_cross_rmt_diagnostic`. Logs are written to ignored `.build/check_all_*.log` files.

On **2026-12-09**, the separate clean publication copy reran `bash scripts/check_all.sh` and obtained **38 PASS / 0 FAIL / 0 SKIP**. This reproduces the previously reported group count; the detailed output is in local ignored `.build/check_all_*.log` files and the script can be rerun from source. The count denotes test/build groups, not individual assertions or physical tests. No automated check can turn the open CH2 physical endurance failure into a PASS.

## Outstanding physical acceptance

1. With the transformer disconnected, verify LOW at boot, each MCPWM output separately and all three outputs simultaneously; scope 100 µs target and maximum 150 µs under Wi-Fi load and each STOP/fault path. A one-channel scope cannot establish inter-channel skew; use two channels or a logic analyzer for simultaneous timing.
2. Only after an accepted AC-off prototype, integrate hardware-ended pulses into an RMT-qualified final candidate, preserving stale-reference and session interlocks; repeat all software checks.
3. Under supervised isolated-AC setup, separately measure actual zero offset, gate phase error, three-lamp endurance, real RMS voltage/power and shutdown behavior. Do not substitute theoretical model values for measured data.

## Image provenance

All files in `docs/images/` were copied **without generated replacements** from the latest desktop academic DOCX. The relationship IDs in `word/document.xml` and `word/_rels/document.xml.rels` were matched to adjacent numbered captions. Original DOCX, author table, student identifiers and email addresses were **not** copied. `web-dashboard.png` already frames only the application; no browser chrome or personal tabs were visible. No technical reading in any scope image was edited.

| Report caption | Embedded original | Repository image |
| --- | --- | --- |
| Figure 1 — functional system block diagram | `image1.png` | [system-architecture.png](images/system-architecture.png) |
| Figure 2 — LDR divider/filter | `image3.png` | [ldr-circuit.png](images/ldr-circuit.png) |
| Figure 3 — H11AA1 detector | `image4.png` | [zero-cross-detector.png](images/zero-cross-detector.png) |
| Figure 4 — optotriac/TRIAC stage | `image5.png` | [triac-driver-circuit.png](images/triac-driver-circuit.png) |
| Figure 5 — ideal phase-angle waveforms | `image8.png` | [phase-angle-waveforms.png](images/phase-angle-waveforms.png) |
| Figure 6 — ideal RMS curve | `image9.png` | [rms-voltage-vs-angle.png](images/rms-voltage-vs-angle.png) |
| Figure 7 — ideal load-power curve | `image10.png` | [load-power-vs-angle.png](images/load-power-vs-angle.png) |
| Figure 8 — control flowchart | `image12.png` | [control-flowchart.png](images/control-flowchart.png) |
| Figure 9 — prototype | `image13.jpg` | [hardware-prototype.jpg](images/hardware-prototype.jpg) |
| Figure 10 — zero-cross scope | `image14.png` | [zero-cross-oscilloscope.png](images/zero-cross-oscilloscope.png) |
| Figure 12 — AC-off GPIO pulse scope | `image16.png` | [gpio-trigger-pulse.png](images/gpio-trigger-pulse.png) |
| Figure 13 — web dashboard | `image17.png` | [web-dashboard.png](images/web-dashboard.png) |
| Figure 14 — lamp operation | `image18.png` | [lamp-operation.png](images/lamp-operation.png) |

Figure 11 is an earlier plot of manually entered AC-off delay deviations, omitted to avoid duplicating the direct scope image or implying it is a waveform capture. Embedded equation images were also omitted because equations are typeset in Markdown.
