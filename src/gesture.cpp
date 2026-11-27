#include "gesture.h"

#include <cmath>

namespace cdtp {
namespace {

float angular_offset(float angle, float neutral) {
    // Normalize each input first so subtracting two finite angles cannot overflow.
    float offset = std::fmod(std::fmod(angle, 360.0f) - neutral, 360.0f);
    if (offset > 180.0f) {
        offset -= 360.0f;
    } else if (offset < -180.0f) {
        offset += 360.0f;
    }
    return offset;
}

float signed_tilt(Direction direction, float pitch, float roll) {
    switch (direction) {
        case Direction::Forward:  return pitch;
        case Direction::Backward: return -pitch;
        case Direction::Left:     return -roll;
        case Direction::Right:    return roll;
        case Direction::Stop:     return 0.0f;
    }
    return 0.0f;
}

}  // namespace

bool DirectionMap::add(Direction direction, Tilt offset) {
    const unsigned index = static_cast<unsigned>(direction) - 1;
    const float length = std::hypot(offset.pitch, offset.roll);
    if (index >= units_.size() || !std::isfinite(length) || length < 22.0f ||
        std::abs(offset.pitch) > 180.0f || std::abs(offset.roll) > 180.0f) {
        return false;
    }
    const Tilt unit{offset.pitch / length, offset.roll / length};
    for (unsigned i = 0; i < units_.size(); ++i) {
        if (i != index && units_[i].pitch * unit.pitch + units_[i].roll * unit.roll > 0.7071068f) {
            return false;
        }
    }
    units_[index] = unit;
    return true;
}

bool DirectionMap::complete() const {
    for (const Tilt unit : units_) {
        if (unit.pitch == 0.0f && unit.roll == 0.0f) return false;
    }
    return true;
}

float DirectionMap::projection(Direction direction, Tilt offset) const {
    const unsigned index = static_cast<unsigned>(direction) - 1;
    if (index >= units_.size()) return 0.0f;
    return units_[index].pitch * offset.pitch + units_[index].roll * offset.roll;
}

GestureClassifier::GestureClassifier(float enter_degrees, float exit_degrees)
    : enter_degrees_(enter_degrees), exit_degrees_(exit_degrees) {}

bool GestureClassifier::calibrate(float pitch, float roll) {
    direction_ = Direction::Stop;
    calibrated_ = std::isfinite(pitch) && std::isfinite(roll)
        && exit_degrees_ > 0.0f
        && exit_degrees_ < enter_degrees_
        && enter_degrees_ <= 180.0f;
    if (calibrated_) {
        neutral_pitch_ = std::fmod(pitch, 360.0f);
        neutral_roll_ = std::fmod(roll, 360.0f);
    }
    return calibrated_;
}

void GestureClassifier::setDirectionMap(const DirectionMap& mapping) {
    directionMap_ = mapping;
    hasDirectionMap_ = mapping.complete();
    resetDirection();
}

bool GestureClassifier::isNeutral(float pitch, float roll) const {
    return calibrated_ && std::hypot(angular_offset(pitch, neutral_pitch_),
                                     angular_offset(roll, neutral_roll_)) < exit_degrees_;
}

Direction GestureClassifier::update(float pitch, float roll) {
    if (!calibrated_ || !std::isfinite(pitch) || !std::isfinite(roll)) {
        direction_ = Direction::Stop;
        return direction_;
    }

    const float pitch_offset = angular_offset(pitch, neutral_pitch_);
    const float roll_offset = angular_offset(roll, neutral_roll_);
    if (hasDirectionMap_) {
        const Tilt offset{pitch_offset, roll_offset};
        if (directionMap_.projection(direction_, offset) >= exit_degrees_) return direction_;
        direction_ = Direction::Stop;
        float best = 0.0f;
        const float minProjection = std::fmax(enter_degrees_, 0.7071068f * std::hypot(pitch_offset, roll_offset));
        for (unsigned i = 1; i <= static_cast<unsigned>(Direction::Right); ++i) {
            const auto candidate = static_cast<Direction>(i);
            const float projection = directionMap_.projection(candidate, offset);
            if (projection >= minProjection && projection > best) {
                best = projection;
                direction_ = candidate;
            }
        }
        return direction_;
    }
    if (signed_tilt(direction_, pitch_offset, roll_offset) >= exit_degrees_) {
        return direction_;
    }

    const float pitch_magnitude = std::abs(pitch_offset);
    const float roll_magnitude = std::abs(roll_offset);
    direction_ = Direction::Stop;
    // Start on the dominant axis. Pitch wins an exact tie.
    if (pitch_magnitude >= roll_magnitude && pitch_magnitude >= enter_degrees_) {
        direction_ = pitch_offset > 0.0f ? Direction::Forward : Direction::Backward;
    } else if (roll_magnitude >= enter_degrees_) {
        direction_ = roll_offset > 0.0f ? Direction::Right : Direction::Left;
    }
    return direction_;
}

}  // namespace cdtp
