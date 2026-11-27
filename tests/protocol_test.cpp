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
    for (uint8_t command = 0; command <= 4; ++command) {
        const CommandFrame sent{command, UINT32_C(0x12345678), UINT32_C(0x90ABCDEF)};
        encodeFrame(sent, bytes);
        require(bytes[3] == 0x78 && bytes[6] == 0x12 &&
                bytes[7] == 0xEF && bytes[10] == 0x90, "wire fields are little endian");
        require(decodeFrame(bytes, sizeof(bytes), decoded), "accepts each of the five commands");
        require(decoded.command == sent.command && decoded.sequence == sent.sequence &&
                decoded.sender_ms == sent.sender_ms, "round trips all fields");
    }
    require(!decodeFrame(nullptr, sizeof(bytes), decoded), "rejects missing payload");
    require(!decodeFrame(bytes, sizeof(bytes) - 1, decoded), "rejects truncated frame");
    require(!decodeFrame(bytes, sizeof(bytes) + 1, decoded), "rejects oversized frame");
    bytes[0] ^= 1;
    require(!decodeFrame(bytes, sizeof(bytes), decoded), "rejects foreign packet marker");
    bytes[0] = kProtocolMagic;
    bytes[1] += 1;
    require(!decodeFrame(bytes, sizeof(bytes), decoded), "rejects protocol version mismatch");
    bytes[1] = kProtocolVersion;
    bytes[2] = 5;
    require(!decodeFrame(bytes, sizeof(bytes), decoded), "rejects unknown command");

    require(isNewerSequence(10, 9), "accepts a newer sequence");
    require(!isNewerSequence(10, 10), "rejects a duplicate sequence");
    require(!isNewerSequence(9, 10), "rejects a late sequence");
    require(isNewerSequence(0, UINT32_MAX), "accepts sequence wrap");
    require(!isNewerSequence(UINT32_MAX, 0), "rejects a late sequence after wrap");
    require(!isNewerSequence(UINT32_C(0x80000000), 0), "rejects ambiguous half-range comparison");

    std::cout << "Protocol tests passed\n";
}
