#pragma once

#include <stdint.h>

namespace config {

// Replace these bytes with the transmitter's printed STA MAC.
constexpr uint8_t kPeerMac[6] = {0xAC, 0xEB, 0xE6, 0x6E, 0x54, 0x08};
constexpr uint8_t kChannel = 6;

}  // namespace config
