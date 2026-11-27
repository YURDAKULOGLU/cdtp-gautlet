#pragma once

#include <stdint.h>

namespace config {

// Replace these bytes with the transmitter's printed STA MAC.
constexpr uint8_t kPeerMac[6] = {0, 0, 0, 0, 0, 0};
constexpr uint8_t kChannel = 6;

}  // namespace config
