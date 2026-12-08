# v0.1.0-alpha.1 — Initial Engineering Prototype

This first public snapshot contains a three-zone, **single-phase isolated 24 V AC** research prototype. It is not a mains-ready or production-qualified lighting product.

## Implemented

- Independent OFF, MANUAL and AUTO control for three 24 V / 10 W lamp zones on ESP32 DevKit V1.
- H11AA1 zero-cross pulse input on GPIO27 and RMT RX shape/period validation.
- LDR feedback on GPIO32/33/34 with channel-specific dark/bright ADC calibration in the `final_hardware` laboratory target.
- Local Wi-Fi dashboard and API served from LittleFS, with theoretical timing limits labeled separately from software-reported telemetry.
- Native controller tests, web/mock checks, PlatformIO build targets, and MATLAB/Python/Simulink analytical models.
- A separate, AC-off MCPWM three-channel hardware-pulse experiment that does not change the locked general firmware.

## Verified evidence

- The clean publication copy passed `bash scripts/check_all.sh` on 2026-12-09: **38 PASS / 0 FAIL / 0 SKIP** across automated test and build groups, including all 11 PlatformIO environments. This is software/build evidence, not physical acceptance.
- The final academic report records 3,541 RMT frames received, 3,540 validated, one format error, and zero queue drops/timeouts in that laboratory session. Mean measured half-cycle interval was 10,008.8 µs.
- A prior **AC-off** GPIO25 scope capture showed an approximately 107 µs pulse at approximately 3.32 V HIGH. Earlier one- and three-lamp MANUAL operation and three-lamp AUTO response were user-reported laboratory observations, not calibrated photometric measurements.

## Experimental and unverified

- `hardware_pulse_test` schedules three MCPWM comparator-generated 100 µs pulses from a software 100 Hz reference with the transformer unplugged. Its physical output width, three-channel alignment and Wi-Fi-loaded endurance have **not** been accepted by scope measurement.
- MCPWM hardware-ended pulses have **not** been integrated into `final_hardware`.
- The 3,200 µs firing-delay floor corresponds to an approximately 90.8% **ideal resistive-model** RMS command cap; it is not measured lamp voltage or power.

## Known limitations

- `final_hardware` failed a physical endurance session: CH2 software-derived HIGH bound 156–158 µs exceeded the unchanged 150 µs software fault threshold. The system closed all gate outputs LOW and required re-enablement. The simultaneous physical CH2 waveform in that failed session was not captured.
- The H11AA1 reference's offset from actual AC zero, the electrical ringing source, real lamp RMS/power/brightness and long-term stability remain unmeasured or unresolved.
- A 100 µs GPIO pulse was observed in an earlier AC-off development setup; this does not qualify the current MCPWM implementation or energized three-lamp timing.
- The original report, student numbers, personal contact details and third-party manufacturer model package are excluded. The approved contributor names appear in the README, and the repository uses the MIT license.

See [testing](testing.md), [hardware](hardware.md), [firmware](firmware.md) and [publication readiness](publication-readiness.md) for provenance, build commands and acceptance steps.
