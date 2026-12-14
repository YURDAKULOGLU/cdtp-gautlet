#ifndef CDTP_GESTURE_H
#define CDTP_GESTURE_H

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

// Proportional command. Both values are in -100..100: speed > 0 drives forward,
// turn > 0 turns right. A diagonal tilt gives both at once, an arc.
struct Drive {
    int8_t speed;
    int8_t turn;
};

// Neutral first, then one tilt forward and one to the right. Backward and left
// are their opposites, so they are never recorded.
constexpr Direction kTeachingOrder[]{Direction::Stop, Direction::Forward, Direction::Right};

// Tilt angles in degrees, measured along the forward and right axes from neutral.
struct DriveLimits {
    float deadzone = 8.0f;   // Inside this the glove commands DUR.
    float forward = 30.0f;   // Full speed forward.
    float backward = 20.0f;  // Full speed backward. The wrist bends back less.
    float turn = 25.0f;      // Full turn rate either way.
};

// A taught axis must be at least this far from neutral.
constexpr float kMinimumTaughtTilt = 12.0f;

class TiltDriver {
public:
    explicit TiltDriver(DriveLimits limits = {});

    // Captures the current pose as neutral. An invalid pose clears calibration.
    bool calibrate(float pitch, float roll);

    // Taught forward and right tilts, as offsets from neutral. They must each be
    // at least kMinimumTaughtTilt long and at least 45 degrees apart.
    bool setAxes(Tilt forward, Tilt right);
    // Back to forward = +pitch, right = +roll.
    void resetAxes();
    // Unit vectors of the axes in use, for storage.
    Tilt forwardAxis() const { return forward_; }
    Tilt rightAxis() const { return right_; }

    // Offset of a pose from neutral, wrapped to -180..180.
    Tilt offset(float pitch, float roll) const;
    // Angles in degrees. Not calibrated or invalid input gives a zero drive.
    Drive update(float pitch, float roll) const;
    bool isNeutral(float pitch, float roll) const;
    bool calibrated() const { return calibrated_; }

    // The larger of the two components names the direction. Zero drive is DUR.
    static Direction dominant(Drive drive);

private:
    // Splits an offset into degrees along the forward and right axes.
    bool components(Tilt offset, float& along_forward, float& along_right) const;

    DriveLimits limits_;
    Tilt neutral_{0.0f, 0.0f};
    Tilt forward_{1.0f, 0.0f};
    Tilt right_{0.0f, 1.0f};
    bool calibrated_ = false;
};

}  // namespace cdtp

#endif
