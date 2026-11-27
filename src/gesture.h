#ifndef CDTP_GESTURE_H
#define CDTP_GESTURE_H

#include <array>
#include <stdint.h>

namespace cdtp {

enum class Direction : uint8_t {
    Stop = 0,
    Forward = 1,
    Backward = 2,
    Left = 3,
    Right = 4,
};

struct Tilt {
    float pitch;
    float roll;
};

constexpr Direction kTeachingOrder[]{Direction::Stop, Direction::Forward, Direction::Backward,
                                     Direction::Right, Direction::Left};

class DirectionMap {
public:
    // Each direction needs a distinct tilt of at least 22 degrees from neutral.
    bool add(Direction direction, Tilt offset);
    bool complete() const;
    float projection(Direction direction, Tilt offset) const;

private:
    std::array<Tilt, 4> units_{};
};

class GestureClassifier {
public:
    // Thresholds must satisfy 0 < exit < enter <= 180 degrees.
    explicit GestureClassifier(float enter_degrees = 18.0f, float exit_degrees = 12.0f);

    // Captures the current pose as neutral. An invalid pose clears calibration.
    bool calibrate(float pitch, float roll);

    // Angles are in degrees. Positive pitch is forward and positive roll is right.
    Direction update(float pitch, float roll);

    // Drops the current command while keeping the calibrated neutral pose.
    void resetDirection() { direction_ = Direction::Stop; }
    void setDirectionMap(const DirectionMap& mapping);
    bool isNeutral(float pitch, float roll) const;

private:
    float enter_degrees_;
    float exit_degrees_;
    float neutral_pitch_ = 0.0f;
    float neutral_roll_ = 0.0f;
    bool calibrated_ = false;
    bool hasDirectionMap_ = false;
    DirectionMap directionMap_;
    Direction direction_ = Direction::Stop;
};

}  // namespace cdtp

#endif
