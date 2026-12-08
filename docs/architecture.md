# System architecture

[README](../README.md) · [Türkçe](../README_TR.md)

The system has **one isolated, single-phase 24 V AC source** and **three independent lamp branches**. It is not a three-phase controller. A 50 Hz source has a 10 ms half-cycle and approximately 100 zero-cross events per second.

![Functional block diagram extracted from final academic report, Figure 1](images/system-architecture.png)

```mermaid
flowchart TD
  AC[24 V AC / 50 Hz isolated transformer] --> Z[H11AA1 zero-cross detector]
  AC --> P[3 fused TRIAC and 10 W lamp branches]
  Z --> RX[GPIO27 RMT RX]
  RX --> V[Pulse shape, period, timeout validator]
  L[3 GL5528 dividers on ADC32/33/34] --> C[Shared three-channel controller]
  UI[LittleFS web panel / Wi-Fi AP] <--> C
  V --> S[Gate schedule eligibility]
  C --> S
  S --> G[GPIO25/26/23 gate drivers]
  G --> P
```

## Control path

1. ADC samples are mapped to each channel's relative brightness range using optional NVS-stored dark/bright endpoints. This is not a calibrated lux measurement.
2. The shared controller applies OFF, MANUAL or AUTO independently to each channel. MANUAL is an ideal RMS voltage command; AUTO responds to relative light and a requested target.
3. The H11AA1 creates a HIGH pulse around zero crossing. The production candidate uses RMT RX to validate pulse shape, width, interval and capture health before accepting a reference.
4. A gate may be scheduled only with valid synchronization, an authorized session, a fresh reference and sufficient future lead time. The 3,200 µs floor reflects RMT delivery and scheduling headroom, not a calibrated zero-offset.
5. A 100 µs gate HIGH is the target. The `final_hardware` GPTimer ISR closure is known to exceed the 150 µs software safety threshold intermittently. The separate MCPWM AC-off experiment aims for hardware-determined LOW, but has no physical acceptance yet.

## Software boundaries

| Layer | Files | Responsibility |
| --- | --- | --- |
| Shared logic | `lib/lighting_core/` | Filtering, mode/target control, phase-delay planning, status serialization |
| Board map and policies | `include/BoardConfig.h`, `ThreeLampPolicy.h`, `ZeroCrossRmtValidator.h`, `LdrCalibration.h` | Pins, gate constraints, RMT validation and ADC normalization |
| General locked firmware | `src/main.cpp` | Simulation or gate-locked hardware monitoring |
| Lab acceptance candidate | `src/final_hardware.cpp` | Real RMT, three GPTimers, 120 s authorization, NVS calibration |
| AC-off research | `src/hardware_pulse_test.cpp` | Software reference and three-channel MCPWM hardware pulses |
| Local UI | `src/WebPanel.cpp`, `web/` | SoftAP, LittleFS files, API and browser panel |

For target-specific status and limitations, see [firmware](firmware.md) and [testing](testing.md). Previous `docs/` stage records preserve historical observations and may contain statements that were accurate only at the time of that stage.
