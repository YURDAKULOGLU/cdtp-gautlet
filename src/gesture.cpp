#include "gesture.h"

#include <cmath>
#include <cstdlib>

namespace cdtp {
namespace {

constexpr float kMinimumAxisSine = 0.7071068f;  // Taught axes at least 45 degrees apart.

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

bool unit(Tilt tilt, Tilt& out) {
    const float length = std::hypot(tilt.pitch, tilt.roll);
    if (!std::isfinite(length) || length < kMinimumTaughtTilt) return false;
    out = {tilt.pitch / length, tilt.roll / length};
    return true;
}

// Maps degrees already past the deadzone to 0..100, reaching 100 at span.
int8_t scale(float degrees, float span) {
    const float fraction = std::fmin(std::fabs(degrees) / span, 1.0f);
    const int value = static_cast<int>(std::lround(fraction * 100.0f));
    return static_cast<int8_t>(degrees > 0.0f ? value : -value);
}

}  // namespace

TiltDriver::TiltDriver(DriveLimits limits) : limits_(limits) {}

bool TiltDriver::calibrate(float pitch, float roll) {
    const bool limits_valid = limits_.deadzone > 0.0f && limits_.forward > limits_.deadzone &&
                              limits_.backward > limits_.deadzone && limits_.turn > limits_.deadzone &&
                              limits_.forward <= 180.0f && limits_.backward <= 180.0f &&
                              limits_.turn <= 180.0f;
    calibrated_ = limits_valid && std::isfinite(pitch) && std::isfinite(roll);
    if (calibrated_) {
        neutral_ = {std::fmod(pitch, 360.0f), std::fmod(roll, 360.0f)};
    }
    return calibrated_;
}

bool TiltDriver::setAxes(Tilt forward, Tilt right) {
    Tilt f{};
    Tilt r{};
    if (!unit(forward, f) || !unit(right, r)) return false;
    const float sine = f.pitch * r.roll - f.roll * r.pitch;
    if (std::fabs(sine) < kMinimumAxisSine) return false;
    forward_ = f;
    right_ = r;
    return true;
}

void TiltDriver::resetAxes() {
    forward_ = {1.0f, 0.0f};
    right_ = {0.0f, 1.0f};
}

Tilt TiltDriver::offset(float pitch, float roll) const {
    return {angular_offset(pitch, neutral_.pitch), angular_offset(roll, neutral_.roll)};
}

bool TiltDriver::components(Tilt o, float& along_forward, float& along_right) const {
    // Solve o = a * forward + b * right. The axes need not be perpendicular.
    const float det = forward_.pitch * right_.roll - forward_.roll * right_.pitch;
    if (std::fabs(det) < 1e-3f) return false;
    along_forward = (o.pitch * right_.roll - o.roll * right_.pitch) / det;
    along_right = (forward_.pitch * o.roll - forward_.roll * o.pitch) / det;
    return std::isfinite(along_forward) && std::isfinite(along_right);
}

Drive TiltDriver::update(float pitch, float roll) const {
    float a = 0.0f;
    float b = 0.0f;
    if (!calibrated_ || !std::isfinite(pitch) || !std::isfinite(roll) ||
        !components(offset(pitch, roll), a, b)) {
        return {0, 0};
    }
    // Circular deadzone: the tilt vector is shortened by the deadzone radius, so
    // speed and turn both start from zero together in every direction. A deadzone
    // per axis would make diagonals snap in.
    const float radius = std::hypot(a, b);
    if (radius <= limits_.deadzone) return {0, 0};
    const float keep = (radius - limits_.deadzone) / radius;
    a *= keep;
    b *= keep;
    return {scale(a, (a >= 0.0f ? limits_.forward : limits_.backward) - limits_.deadzone),
            scale(b, limits_.turn - limits_.deadzone)};
}

bool TiltDriver::isNeutral(float pitch, float roll) const {
    const Drive drive = update(pitch, roll);
    return calibrated_ && drive.speed == 0 && drive.turn == 0;
}

Direction TiltDriver::dominant(Drive drive) {
    if (drive.speed == 0 && drive.turn == 0) return Direction::Stop;
    if (std::abs(drive.speed) >= std::abs(drive.turn)) {
        return drive.speed > 0 ? Direction::Forward : Direction::Backward;
    }
    return drive.turn > 0 ? Direction::Right : Direction::Left;
}

}  // namespace cdtp
