#pragma once

#include <stdint.h>

namespace config {

// Replace these bytes with the receiver's printed STA MAC.
constexpr uint8_t kPeerMac[6] = {0x1C, 0xDB, 0xD4, 0xD3, 0x2B, 0xF0};
constexpr uint8_t kChannel = 6;

// ESP32-C3 SuperMini perfboard layout.
constexpr int kSdaPin = 5;
constexpr int kSclPin = 7;
constexpr int kCalibrationButtonPin = 6;
// Common-cathode RGB LED through 330 ohm resistors. Blue is not wired.
// Pins found on the board with tools/diagnostics/cdtp-pin-probe.
constexpr int kGreenLedPin = 3;
constexpr int kRedLedPin = 4;
constexpr uint8_t kImuAddress = 0x68;
// Accelerometer zero offset in raw counts (x, y, z) at +/-2 g, 16384 counts per g.
// This glove's 0x70 module has a large Z offset, about -0.72 g. Fitted
// 2026-12-14 from a recording with 90 degree tilts each way: with these values
// every still sample reads 0.99 to 1.01 g. Send 'r' for raw counts to refit
// after changing the module. A healthy module is near {0, 0, 0}.
constexpr float kAccelOffsetCounts[3] = {425.0f, 3093.0f, -11796.0f};
// Gyroscope rate at rest in deg/s (x, y, z), from the same recording.
constexpr float kGyroBiasDps[3] = {4.29f, -1.75f, -1.81f};
// How quickly the accelerometer corrects the gyroscope angle. Longer ignores
// hand motion better; shorter removes gyroscope drift faster.
constexpr float kFusionSeconds = 0.5f;
// An I2C read failure keeps the last good drive for this long before falling
// to DUR. Shorter than the receiver's 300 ms link timeout.
constexpr uint32_t kHoldRejectedMs = 240;

constexpr bool kSwapPitchRoll = false;
constexpr int kPitchSign = 1;
constexpr int kRollSign = 1;
// Proportional drive, in degrees from neutral along the forward and right axes.
constexpr float kDeadzoneDegrees = 8.0f;      // DUR inside this.
constexpr float kFullForwardDegrees = 30.0f;  // Full speed forward.
constexpr float kFullBackwardDegrees = 20.0f; // Full speed backward.
constexpr float kFullTurnDegrees = 25.0f;     // Full turn rate.

}  // namespace config
