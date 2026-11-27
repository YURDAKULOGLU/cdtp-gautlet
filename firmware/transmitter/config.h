#pragma once

#include <stdint.h>

namespace config {

// Replace these bytes with the receiver's printed STA MAC.
constexpr uint8_t kPeerMac[6] = {0, 0, 0, 0, 0, 0};
constexpr uint8_t kChannel = 6;

// ESP32-C3 SuperMini perfboard layout.
constexpr int kSdaPin = 5;
constexpr int kSclPin = 7;
constexpr int kCalibrationButtonPin = 6;
constexpr uint8_t kImuAddress = 0x68;

constexpr bool kSwapPitchRoll = false;
constexpr int kPitchSign = 1;
constexpr int kRollSign = 1;
constexpr float kEnterDegrees = 18.0f;
constexpr float kExitDegrees = 12.0f;

}  // namespace config
