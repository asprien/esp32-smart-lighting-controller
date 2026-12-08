# Hardware and wiring

[README](../README.md) · [Architecture](architecture.md)

## Components

| Part | Quantity | Function / reported rating |
| --- | ---: | --- |
| ESP32 DevKit V1 / WROOM-32 | 1 | 3.3 V GPIO and ADC controller |
| GL5528 | 3 | Light-dependent resistors |
| BC337 | 3 | MOC3052M LED driver transistors |
| MOC3052M | 3 | Random-phase optotriac drivers |
| BTA06-600TW | 3 | Power TRIACs |
| H11AA1 | 1 | Isolated AC zero-cross sensing |
| Transformer | 1 | Isolated 24 V AC / 50 Hz / 50 VA |
| Halogen lamps | 3 | 24 V / 10 W each |
| Fuses | Primary and branch fuses | Report component list states T2A / T1A; verify fitted parts before hardware work |

The three nominal lamp loads total 30 W at rated voltage; nominal equivalent resistance **per lamp** is $24^2/10=57.6\ \Omega$. The model does not account for the temperature-dependent resistance of real halogen filaments.

## GPIO map

| Signal | Pin | Source of truth |
| --- | ---: | --- |
| LDR 1 / 2 / 3 ADC | GPIO32 / GPIO33 / GPIO34 | `include/BoardConfig.h` |
| H11AA1 HIGH pulse | GPIO27 | `include/BoardConfig.h` |
| Driver 1 / 2 / 3 | GPIO25 / GPIO26 / GPIO23 | `include/BoardConfig.h` |

![Report Figure 2: one-channel LDR divider and filter](images/ldr-circuit.png)

The report's divider connects GL5528 to 3.3 V and a resistor to DC GND, with the ADC node between them and a filter capacitor to ground. The drawing uses symbolic $R_s$ and $C$; their exact fitted values are not established by firmware. Keep ADC input within ESP32 limits.

![Report Figure 3: H11AA1 isolated zero-cross detector](images/zero-cross-detector.png)

The report drawing shows AC-side series resistors, optocoupler isolation and a pulled-up output at GPIO27. Its HIGH pulse occurs around the zero crossing; neither the rising threshold crossing nor the pulse midpoint has been calibrated to the actual AC zero. Reported falling-edge ringing produced 3–4 µs extra GPIO edges in early ISR-based diagnostics. RMT RX pulse validation passed later; the electrical ringing source remains unresolved.

![Report Figure 4: BC337, MOC3052M and BTA06-600TW one-channel stage](images/triac-driver-circuit.png)

The figure depicts the 3.3 V GPIO driving a BC337 transistor stage, a 5 V MOC3052M LED supply and the optotriac/TRIAC power branch. It is a **report figure**, not a fabrication-ready netlist or proof of creepage, component derating or fuse coordination. The lamps share one isolated single-phase secondary and have separate TRIAC branches.

## LDR calibration

`final_hardware` samples three raw 12-bit ADC codes. `include/LdrCalibration.h` accepts dark and bright endpoints in 0–4095, in either polarity, with at least 100 counts between them. The relative result is clamped to 0–100%; valid endpoints persist in ESP32 NVS (`ldr-cal-v1`). With session locked and all channels OFF, serial `CAL SHOW`, `CAL CH1 <dark> <bright>` (similarly CH2/CH3) and `CAL RESET CH1` are available. Use measurements from the actual installed divider and lighting conditions. The final report records one set of **example fixture codes**: CH1 0/4095, CH2 0/3667, CH3 3/4095. These are not lux or universal factory calibration.

## Physical prototype and handling

![Report Figure 9: physical three-zone prototype](images/hardware-prototype.jpg)

The academic report describes a bench prototype; selected original images are reproduced with provenance in [testing](testing.md#image-provenance). The latest reported laboratory state removed the physical switch temporarily while retaining fuses. Do not infer a current switch or transformer state from the photograph. Physical measurements and re-energizing require a new supervised electrical check; repository builds do not authorize it.
