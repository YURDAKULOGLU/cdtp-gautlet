#pragma once

#include <stdint.h>

namespace cdtp {

enum class TeachingStatus : uint8_t {
    Inactive, Waiting, Capturing, RetryPose, RetryStill, RetryImu, RetrySave, Done
};

constexpr unsigned kTeachingSteps = 5;

constexpr uint8_t kProtocolMagic = 0xC7;
constexpr uint8_t kProtocolVersion = 1;
constexpr uint8_t kPacketSize = 11;
constexpr uint32_t kSendIntervalMs = 40;
constexpr uint32_t kLinkTimeoutMs = 300;

struct CommandFrame {
  uint8_t command;
  uint32_t sequence;
  uint32_t sender_ms;
};

inline void writeUint32(uint8_t* bytes, uint32_t value) {
  for (uint8_t i = 0; i < 4; ++i) {
    bytes[i] = static_cast<uint8_t>(value >> (i * 8));
  }
}

inline uint32_t readUint32(const uint8_t* bytes) {
  uint32_t value = 0;
  for (uint8_t i = 0; i < 4; ++i) {
    value |= static_cast<uint32_t>(bytes[i]) << (i * 8);
  }
  return value;
}

inline void encodeFrame(const CommandFrame& frame, uint8_t* bytes) {
  bytes[0] = kProtocolMagic;
  bytes[1] = kProtocolVersion;
  bytes[2] = frame.command;
  writeUint32(bytes + 3, frame.sequence);
  writeUint32(bytes + 7, frame.sender_ms);
}

inline bool decodeFrame(const uint8_t* bytes, int size, CommandFrame& frame) {
  if (!bytes || size != kPacketSize || bytes[0] != kProtocolMagic ||
      bytes[1] != kProtocolVersion || bytes[2] > 4) {
    return false;
  }

  frame = {bytes[2], readUint32(bytes + 3), readUint32(bytes + 7)};
  return true;
}

inline bool isNewerSequence(uint32_t sequence, uint32_t previous) {
  const uint32_t delta = sequence - previous;
  return delta != 0 && delta < UINT32_C(0x80000000);
}

}  // namespace cdtp
