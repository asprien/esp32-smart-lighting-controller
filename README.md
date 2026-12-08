# ESP32 Smart Lighting Controller

**English** · [Türkçe](README_TR.md)

## Project Overview

Three independently controlled **24 V AC lighting zones on one single-phase supply**. An ESP32 reads three LDRs, validates an isolated H11AA1 zero-cross pulse with RMT RX, and schedules phase-angle TRIAC commands. A local Wi-Fi dashboard exposes OFF, MANUAL and AUTO control.

![Original project dashboard with all channels OFF](docs/images/web-dashboard.png)

> **Engineering prototype for an isolated 24 V AC laboratory supply only; never connect it directly to mains.** Three-lamp MANUAL and AUTO operation was observed in laboratory trials, but the `final_hardware` endurance run failed its 150 µs gate HIGH limit. An isolated MCPWM pulse experiment has only passed builds and software tests. Neither final hardware acceptance nor long-term stability is claimed.

## Project Highlights

| Area | Implemented evidence | Current boundary |
| --- | --- | --- |
| Three-zone control | Independent MANUAL/AUTO/OFF and user-reported lamp trials | No calibrated photometric measurement |
| Zero-cross reference | RMT RX pulse-shape and period validation; 3,540/3,541 report frames valid | Actual AC-zero-to-H11AA1 offset unmeasured |
| Timing | 100 µs target; 3,200 µs minimum requested firing delay | ISR-based final target exceeded 150 µs in one CH2 endurance run |
| Hardware pulse research | Three-channel MCPWM comparator prototype, isolated from the final target | No physical scope acceptance yet |
| Reproducibility | **38/38 automated build and test groups passed**; PlatformIO, native and MATLAB/Simulink | Physical tests require supervised lab setup |

## Key Features

- Three independent channels, with per-channel ADC endpoint calibration stored in NVS.
- RMT RX checks pulse width, period, terminal LOW and capture health before granting synchronization.
- Wi-Fi SoftAP dashboard served from LittleFS at `http://192.168.4.1/` when local credentials and assets are installed.
- Explicit, time-limited laboratory gate authorization; LOW on startup, OFF, DISABLE, faults and synchronization loss.
- Separate monitor, diagnostic, lamp-test, final-candidate and AC-off MCPWM experiment build targets.

## System Architecture

![Original report block diagram: one AC source and three channels](docs/images/system-architecture.png)

```mermaid
flowchart LR
  L[3 × GL5528 LDR] --> A[ESP32 ADC and control]
  Z[H11AA1 on isolated 24 V AC] --> R[RMT RX validation] --> A
  W[Local web dashboard] <--> A
  A --> T[Three independently scheduled gate outputs]
  T --> D[BC337 + MOC3052M + BTA06 stages]
  D --> P[3 × 24 V / 10 W lamps]
```

This is **single-phase, three-zone** control, not a three-phase system. See [architecture](docs/architecture.md) and [hardware](docs/hardware.md).

## Hardware Components

| Component | Quantity / rating | Role |
| --- | --- | --- |
| ESP32 DevKit V1 / WROOM-32 | 1 | Controller, ADC, RMT, timers, local AP |
| GL5528 LDR | 3 | Relative ambient-light sensing |
| H11AA1 | 1 | Isolated zero-cross pulse sensing |
| BC337 / MOC3052M / BTA06-600TW | 3 each | Transistor, random-phase optotriac and TRIAC stage |
| Isolated transformer | 24 V AC / 50 Hz / 50 VA | Single-phase source |
| Halogen lamp | 3 × 24 V / 10 W | Independent loads |

## GPIO Pin Mapping

| Channel | LDR ADC | TRIAC driver |
| --- | ---: | ---: |
| 1 | GPIO32 | GPIO25 |
| 2 | GPIO33 | GPIO26 |
| 3 | GPIO34 | GPIO23 |

H11AA1 output: **GPIO27**. Values are defined in [`BoardConfig.h`](include/BoardConfig.h); its main-firmware physical gate lock remains `false`.

## TRIAC Phase-Angle Control

For an **ideal resistive load**, with firing angle $\alpha$ measured from the actual AC zero:

$$V_{\mathrm{RMS}}(\alpha)=V_s\sqrt{1-\frac{\alpha}{\pi}+\frac{\sin(2\alpha)}{2\pi}},\qquad P(\alpha)=\frac{V_{\mathrm{RMS}}^2}{R}.$$

Here $V_s=24\ \mathrm{V}$, $R=57.6\ \Omega$ nominally, and one 50 Hz half-cycle is 10 ms. The development delay floor of 3,200 µs corresponds to an **ideal-model** maximum of about 90.8% of source RMS. It is not a measured lamp voltage, physical phase angle or efficiency. [Model assumptions](docs/matlab-analysis.md).

![Ideal MATLAB phase-angle waveforms from the final report](docs/images/phase-angle-waveforms.png)

## Zero-Cross Detection

The H11AA1 produces a HIGH pulse near each zero crossing. The rising edge's offset from the **actual AC zero was not measured**. A roughly 470 µs oscilloscope pulse width does not establish that offset.

![Original H11AA1 oscilloscope capture](docs/images/zero-cross-oscilloscope.png)

## RMT Signal Validation

RMT RX checks pulse shape and interval and estimates a reference timestamp from the captured frame. The report records 3,540 validated frames of 3,541 received, with mean half-cycle period 10,008.8 µs. See [firmware](docs/firmware.md) and [testing](docs/testing.md).

## Firmware Architecture

`lib/lighting_core/` holds the shared three-zone controller, filtering, control service and gate plan. `src/main.cpp` is the locked general firmware; `src/final_hardware.cpp` is a separate, RMT-qualified laboratory acceptance candidate. The latter still uses GPTimer ISR gate closure and has a known endurance failure. Diagnostic and lamp targets remain separate. [Target map](docs/firmware.md).

## Hardware Timing and MCPWM Development

`hardware_pulse_test` explores three independent MCPWM timer/operator paths: hardware compare events set HIGH and LOW 100 ticks apart at 1 MHz, with a 150-tick LOW fallback. It uses a **software 100 Hz reference with AC unplugged** and has no physical PASS result. It is not integrated into `final_hardware`. [Experiment design and procedure](docs/HARDWARE_PULSE_TEST.md).

![AC-off GPIO25 control-pulse capture from an earlier development test; approximately 107 µs](docs/images/gpio-trigger-pulse.png)

## Manual and Automatic Control Modes

OFF requests no gate pulse. MANUAL sets an RMS-command percentage; AUTO adjusts the command from the channel's relative LDR reading and target. Channels retain independent state. The physical delay floor can cap high-power commands regardless of requested percentage. These displayed percentages are commands and model estimates, not measured lux or lamp output.

## Web Interface

The local panel displays per-zone mode, sensor reading, target, ideal angle/RMS and applicable physical timing cap. `GET /api/status` and `POST /api/channels/{1|2|3}` back the interface. It runs without internet access; the HTTP SoftAP is for a supervised local setup. [Web interface details](docs/web-interface.md).

## LDR Sensor Calibration

Each channel accepts dark and bright raw ADC endpoints (0–4095, at least 100 counts apart) through serial `CAL` commands in `final_hardware`. Endpoints persist in NVS. The report records example codes of 0/4095, 0/3667 and 3/4095; they are fixture-specific **relative** calibration, not lux. [Calibration procedure](docs/hardware.md#ldr-calibration).

## MATLAB Analysis

The MATLAB script and archived figures compare ideal analytical and sampled resistive-load results. Python, Simulink and PSpice material is retained under `simulations/`. These are **models**, not measured RMS, power savings or physical brightness. [Analysis and reproducibility](docs/matlab-analysis.md).

![Ideal-model RMS voltage versus firing angle](docs/images/rms-voltage-vs-angle.png)

## Hardware Prototype

![Original laboratory prototype photograph](docs/images/hardware-prototype.jpg)

## Experimental Results

| Observation | Evidence / limit |
| --- | --- |
| Zero-cross oscilloscope pulse | Approximately 470 µs HIGH near 100 Hz, reported lab measurement |
| RMT capture | 3,541 received; 3,540 validated; 1 format error; 0 queue drops and timeouts, final report |
| GPIO25 pulse | Approximately 107 µs and 3.32 V HIGH, **AC-off earlier development test** |
| One- and three-lamp control | MANUAL observed; three-lamp AUTO observed by user; no measured light output |
| Final GPTimer endurance | **FAIL**: CH2 software HIGH bound 156–158 µs, above 150 µs; outputs closed LOW and re-enable required |
| MCPWM physical pulse/endurance | **Not tested**; builds and software plan tests only |

Further provenance, run scope and uncertainties: [testing](docs/testing.md).

## Safety Mechanisms

The general firmware's physical gate lock is `false`. Laboratory targets require explicit authorization; `final_hardware` permits at most 120 s, only after valid RMT sync, ready web service and all channels OFF. Faults, stale references, loss of sync and timeout close the session. The 150 µs software fault threshold is unchanged; the existing ISR path **did not enforce a physical 150 µs maximum**. [Safety details](docs/firmware.md#safety-interlocks).

## Getting Started

Requires PlatformIO CLI, Python 3 and a C++17 compiler. Optional model checks use MATLAB/Simulink; Python dependencies are in `simulations/requirements.txt`.

```bash
python3 -m venv .venv
.venv/bin/pip install -r simulations/requirements.txt
bash scripts/check_all.sh
```

The full script compiles all configured targets and writes ignored logs to `.build/`. It does **not** flash hardware.

## Build and Flash Instructions

```bash
pio run -e native
pio run -e hardware_monitor
pio run -e final_hardware
pio run -e hardware_pulse_test
```

Only for an authorized, electrically checked lab setup, a gate-locked monitor can be flashed with `pio run -e hardware_monitor -t upload`. To serve the panel, create `include/WifiSecrets.local.h` from the example using a private WPA2 passphrase, then run `bash scripts/prepare_web_assets.sh` and `pio run -e hardware_monitor -t uploadfs`. The local credentials and `data/` are ignored. **No flashing or AC energizing was performed for this publication preparation.** [Build targets and prerequisites](docs/firmware.md#build-and-flash).

## Repository Structure

```text
include/ & lib/lighting_core/  Shared configuration and control
src/                           Firmware and isolated lab targets
web/                           LittleFS dashboard source and mock server
tests/ & scripts/               Native, web and build checks
simulations/                    MATLAB, Python, Simulink and PSpice
docs/ & docs/images/           Technical notes and original report figures
```

## Known Limitations

- `final_hardware` failed CH2 pulse-width endurance; MCPWM has not passed physical scope validation or been integrated.
- H11AA1 electrical ringing source, actual AC-zero offset and physical phase error remain unresolved.
- Real lamp RMS voltage, power, brightness, energy savings and long-duration stability were not measured.
- Older stage notes describe their own test dates; [current evidence summary](docs/testing.md) takes precedence for publication status.

## Future Improvements

Measure all three MCPWM pulses under simultaneous Wi-Fi load with AC disconnected; integrate only after acceptance, then repeat RMT-qualified AC tests, characterize the zero-offset and quantify real lamp RMS/power with suitable isolated instruments.

## Contributors

Acknowledged contributors: **Mustafa Serdar Sökmen**, **Sude Yılmaz** and **Sıla Kara**. Firmware, circuit design, modeling, laboratory testing and documentation were collaborative work; individual role assignments are not asserted here. The original academic report, student numbers and personal contact details are excluded from this repository.

## References

- [Espressif ESP32 RMT driver guide](https://docs.espressif.com/projects/esp-idf/en/v5.3/esp32/api-reference/peripherals/rmt.html)
- [Espressif ESP32 MCPWM driver guide](https://docs.espressif.com/projects/esp-idf/en/v5.3/esp32/api-reference/peripherals/mcpwm.html)
- [PlatformIO Espressif32 platform documentation](https://docs.platformio.org/en/latest/platforms/espressif32.html)
- Local academic final report, retained outside the repository; its selected original figures are listed in [image provenance](docs/testing.md#image-provenance).

**License:** [MIT](LICENSE). The contributors approved publication and use of the selected original project figures; [image provenance](docs/testing.md#image-provenance) records their source.

See the [publication record](docs/publication-readiness.md) for the content and privacy review.
