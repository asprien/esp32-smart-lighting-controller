#pragma once

// ESP32 DevKit V1 / WROOM-32 fiziksel baglanti eslemesi.
// Gate cikis izni AC zamanlama ve yuk testleri tamamlanana kadar kapali kalir.
namespace BoardConfig {
inline constexpr int kZeroCrossInput = 27;
inline constexpr int kLdrInputs[3] = {32, 33, 34};
inline constexpr int kTriacGateDriverOutputs[3] = {25, 26, 23};
inline constexpr int kChannelCount = 3;
inline constexpr bool kEnablePhysicalGateOutputs = false;
inline constexpr int kAdcDark[3] = {0, 0, 0};
inline constexpr int kAdcBright[3] = {4095, 4095, 4095};
inline constexpr unsigned kGatePulseWidthUs = 100;
}  // namespace BoardConfig
