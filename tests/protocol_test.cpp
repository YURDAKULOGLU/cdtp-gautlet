#include "protocol.h"

#include <cstdlib>
#include <iostream>

using namespace cdtp;

void require(bool condition, const char* description) {
    if (!condition) {
        std::cerr << "FAIL: " << description << '\n';
        std::exit(EXIT_FAILURE);
    }
}

int main() {
    uint8_t bytes[kPacketSize];
    CommandFrame decoded{};
    // command, speed, turn: each must agree with TiltDriver::dominant.
    const CommandFrame drives[] = {{0, 0, 0, 0, 0},     {1, 100, 0, 0, 0}, {2, -100, 30, 0, 0},
                                   {3, 10, -60, 0, 0},  {4, 0, 45, 0, 0},  {1, 60, 40, 0, 0}};
    for (CommandFrame sent : drives) {
        sent.sequence = UINT32_C(0x12345678);
        sent.sender_ms = UINT32_C(0x90ABCDEF);
        encodeFrame(sent, bytes);
        require(bytes[5] == 0x78 && bytes[8] == 0x12 &&
                bytes[9] == 0xEF && bytes[12] == 0x90, "wire fields are little endian");
        require(decodeFrame(bytes, sizeof(bytes), decoded), "accepts consistent drives");
        require(decoded.command == sent.command && decoded.speed == sent.speed &&
                decoded.turn == sent.turn && decoded.sequence == sent.sequence &&
                decoded.sender_ms == sent.sender_ms, "round trips all fields");
    }
    require(!decodeFrame(nullptr, sizeof(bytes), decoded), "rejects missing payload");
    require(!decodeFrame(bytes, sizeof(bytes) - 1, decoded), "rejects truncated frame");
    require(!decodeFrame(bytes, sizeof(bytes) + 1, decoded), "rejects oversized frame");
    bytes[0] ^= 1;
    require(!decodeFrame(bytes, sizeof(bytes), decoded), "rejects foreign packet marker");
    bytes[0] = kProtocolMagic;
    bytes[1] = 1;
    require(!decodeFrame(bytes, sizeof(bytes), decoded), "rejects version 1 frames");
    bytes[1] = kProtocolVersion;
    require(decodeFrame(bytes, sizeof(bytes), decoded), "restored frame decodes");
    bytes[2] = 5;
    require(!decodeFrame(bytes, sizeof(bytes), decoded), "rejects unknown command");
    bytes[2] = 2;
    require(!decodeFrame(bytes, sizeof(bytes), decoded), "rejects a command that contradicts the drive");
    bytes[2] = 1;
    bytes[3] = static_cast<uint8_t>(101);
    require(!decodeFrame(bytes, sizeof(bytes), decoded), "rejects speed above 100");
    bytes[3] = 60;
    bytes[4] = static_cast<uint8_t>(-101);
    require(!decodeFrame(bytes, sizeof(bytes), decoded), "rejects turn below -100");

    require(isNewerSequence(10, 9), "accepts a newer sequence");
    require(!isNewerSequence(10, 10), "rejects a duplicate sequence");
    require(!isNewerSequence(9, 10), "rejects a late sequence");
    require(isNewerSequence(0, UINT32_MAX), "accepts sequence wrap");
    require(!isNewerSequence(UINT32_MAX, 0), "rejects a late sequence after wrap");
    require(!isNewerSequence(UINT32_C(0x80000000), 0), "rejects ambiguous half-range comparison");

    std::cout << "Protocol tests passed\n";
}
