#pragma once

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <string_view>

#include "gesture.h"
#include "protocol.h"

namespace usb_sim {

using cdtp::Direction;
using cdtp::TeachingStatus;

enum class Status { Disconnected, Waiting, Invalid, Uncalibrated, Ready, Stale };

struct Sample {
    uint32_t sequence{};
    unsigned state{};
    float pitch{};
    float roll{};
    unsigned command{};
    int speed{};
    int turn{};
};

template <typename T>
bool number(std::string_view field, T& output) {
    const auto result = std::from_chars(field.data(), field.data() + field.size(), output);
    return result.ec == std::errc{} && result.ptr == field.data() + field.size();
}

// CDTP2,sequence,state,pitch,roll,command,speed,turn
inline bool parse(std::string_view line, Sample& sample) {
    constexpr std::string_view prefix = "CDTP2,";
    if (line.substr(0, prefix.size()) != prefix) {
        return false;
    }
    line.remove_prefix(prefix.size());
    std::array<std::string_view, 7> fields{};
    for (std::size_t i = 0; i < fields.size() - 1; ++i) {
        const auto comma = line.find(',');
        if (comma == std::string_view::npos || comma == 0) {
            return false;
        }
        fields[i] = line.substr(0, comma);
        line.remove_prefix(comma + 1);
    }
    fields.back() = line;
    return !line.empty()
        && number(fields[0], sample.sequence)
        && number(fields[1], sample.state) && sample.state <= 3
        && number(fields[2], sample.pitch) && std::isfinite(sample.pitch) && std::abs(sample.pitch) <= 180
        && number(fields[3], sample.roll) && std::isfinite(sample.roll) && std::abs(sample.roll) <= 180
        && number(fields[4], sample.command)
        && number(fields[5], sample.speed)
        && number(fields[6], sample.turn)
        && sample.command <= static_cast<unsigned>(Direction::Right)
        && cdtp::validDrive(static_cast<uint8_t>(sample.command), sample.speed, sample.turn)
        && (sample.state >= 2 || sample.command == 0)
        && (sample.state != 3 || sample.command != 0);  // Only a moving drive is held.
}

class Stream {
public:
    static constexpr uint64_t kTimeoutMs = 350;

    void connect(uint64_t now) {
        disconnect();
        status = Status::Waiting;
        lastFrame_ = now;
    }

    void disconnect() {
        clear(Status::Disconnected);
        length_ = 0;
        discarding_ = false;
        hasSequence_ = false;
        teachingAvailable = false;
        teachingStep = 0;
        teachingStatus = TeachingStatus::Inactive;
    }

    void tick(uint64_t now) {
        if (status != Status::Disconnected && status != Status::Stale
            && now - lastFrame_ >= kTimeoutMs) {
            clear(Status::Stale);
            hasSequence_ = false;
            length_ = 0;
            discarding_ = false;
        }
    }

    void feed(std::string_view bytes, uint64_t now) {
        if (status == Status::Disconnected) {
            return;
        }
        tick(now);
        for (const char byte : bytes) {
            if (byte == '\n') {
                if (!discarding_ && length_ > 0) {
                    if (buffer_[length_ - 1] == '\r') {
                        --length_;
                    }
                    accept(std::string_view(buffer_.data(), length_), now);
                }
                discarding_ = false;
                length_ = 0;
            } else if (!discarding_) {
                if (length_ == buffer_.size()) {
                    clear(Status::Invalid);
                    discarding_ = true;
                } else {
                    buffer_[length_++] = byte;
                }
            }
        }
    }

    Status status = Status::Disconnected;
    Direction direction = Direction::Stop;
    int speed = 0;  // -100..100, forward positive.
    int turn = 0;   // -100..100, right positive.
    float pitch = 0;
    float roll = 0;
    bool teachingAvailable = false;
    unsigned teachingStep = 0;
    TeachingStatus teachingStatus = TeachingStatus::Inactive;

    bool teaching() const {
        return teachingStatus != TeachingStatus::Inactive && teachingStatus != TeachingStatus::Done;
    }

private:
    void clear(Status next) {
        status = next;
        direction = Direction::Stop;
        speed = 0;
        turn = 0;
        pitch = 0;
        roll = 0;
    }

    void accept(std::string_view line, uint64_t now) {
        constexpr std::string_view teachingPrefix = "CDTPCAL,";
        if (line.substr(0, teachingPrefix.size()) == teachingPrefix) {
            line.remove_prefix(teachingPrefix.size());
            const auto separator = line.find(',');
            unsigned step = 0;
            unsigned state = 0;
            if (separator != std::string_view::npos && number(line.substr(0, separator), step) &&
                number(line.substr(separator + 1), state) && state <= static_cast<unsigned>(TeachingStatus::Done) &&
                (static_cast<TeachingStatus>(state) == TeachingStatus::Done ? step == cdtp::kTeachingSteps : step < cdtp::kTeachingSteps)) {
                teachingAvailable = true;
                teachingStep = step;
                teachingStatus = static_cast<TeachingStatus>(state);
            }
            return;
        }
        Sample sample{};
        if (!parse(line, sample)
            || (hasSequence_ && !cdtp::isNewerSequence(sample.sequence, lastSequence_))) {
            clear(Status::Invalid);
            return;
        }
        lastFrame_ = now;
        lastSequence_ = sample.sequence;
        hasSequence_ = true;
        if (sample.state == 0) {
            clear(Status::Invalid);
            return;
        }
        // State 3 repeats the last good drive across a rejected sample: still ready.
        status = sample.state == 1 ? Status::Uncalibrated : Status::Ready;
        pitch = sample.pitch;
        roll = sample.roll;
        direction = static_cast<Direction>(sample.command);
        speed = sample.speed;
        turn = sample.turn;
    }

    std::array<char, 96> buffer_{};
    std::size_t length_ = 0;
    bool discarding_ = false;
    bool hasSequence_ = false;
    uint64_t lastFrame_ = 0;
    uint32_t lastSequence_ = 0;
};

}  // namespace usb_sim
