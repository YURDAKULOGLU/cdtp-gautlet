#include "gesture.h"

#include <cstdlib>
#include <iostream>
#include <limits>

using cdtp::Direction;
using cdtp::Drive;
using cdtp::TiltDriver;

void require(bool condition, const char* description) {
    if (!condition) {
        std::cerr << "FAIL: " << description << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool same(Drive drive, int speed, int turn) { return drive.speed == speed && drive.turn == turn; }

int main() {
    // Default limits: deadzone 8, forward 30, backward 20, turn 25 degrees.
    TiltDriver driver;
    require(same(driver.update(55.0f, 0.0f), 0, 0), "waits for calibration");
    require(!driver.isNeutral(0.0f, 0.0f), "not neutral before calibration");
    require(driver.calibrate(10.0f, -5.0f), "calibrates an offset neutral pose");
    require(same(driver.update(10.0f, -5.0f), 0, 0), "neutral is DUR");
    require(same(driver.update(18.0f, -5.0f), 0, 0), "deadzone edge is DUR");
    require(driver.update(19.0f, -5.0f).speed > 0, "just past the deadzone moves");
    require(same(driver.update(29.0f, -5.0f), 50, 0), "forward is proportional");
    require(same(driver.update(40.0f, -5.0f), 100, 0), "forward reaches full speed at 30 degrees");
    require(same(driver.update(70.0f, -5.0f), 100, 0), "forward is clamped");
    require(same(driver.update(-4.0f, -5.0f), -50, 0), "backward is proportional over its shorter range");
    require(same(driver.update(-10.0f, -5.0f), -100, 0), "backward reaches full speed at 20 degrees");
    require(driver.update(10.0f, 20.0f).turn == 100 && driver.update(10.0f, -30.0f).turn == -100,
            "turn reaches full rate either way");

    const Drive diagonal = driver.update(29.0f, 8.0f);
    require(diagonal.speed > 0 && diagonal.turn > 0, "a diagonal tilt drives and turns at once");
    const Drive edge = driver.update(16.0f, 1.0f);  // 6 and 6 degrees: 8.5 from neutral.
    require(edge.speed > 0 && edge.turn > 0 && edge.speed < 10 && edge.turn < 10,
            "a diagonal leaves the deadzone smoothly on both axes");
    require(same(driver.update(15.0f, 0.0f), 0, 0), "5 and 5 degrees is inside the circular deadzone");
    require(TiltDriver::dominant(diagonal) == Direction::Forward, "the larger component names the direction");
    require(TiltDriver::dominant({0, 0}) == Direction::Stop, "zero drive is DUR");
    require(TiltDriver::dominant({-40, 20}) == Direction::Backward, "backward dominates a smaller turn");
    require(TiltDriver::dominant({10, -60}) == Direction::Left, "left dominates a smaller speed");
    require(TiltDriver::dominant({30, 30}) == Direction::Forward, "speed wins an exact tie");

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    require(same(driver.update(nan, -5.0f), 0, 0), "invalid pitch stops");
    require(same(driver.update(10.0f, inf), 0, 0), "invalid roll stops");
    require(!driver.calibrate(10.0f, inf), "rejects invalid calibration");
    require(same(driver.update(55.0f, -5.0f), 0, 0), "invalid calibration clears neutral");
    require(driver.calibrate(179.0f, -179.0f), "calibrates near the angle boundary");
    require(same(driver.update(-179.0f, 179.0f), 0, 0), "wraparound does not create motion");
    require(driver.update(-160.0f, 181.0f).speed > 0, "wraps a positive pitch tilt");

    // Taught axes: forward is a roll tilt, right is a pitch tilt, not exactly perpendicular.
    TiltDriver taught;
    require(!taught.setAxes({0.0f, 10.0f}, {-30.0f, 0.0f}), "rejects a forward tilt under 12 degrees");
    require(!taught.setAxes({0.0f, -30.0f}, {8.0f, -30.0f}), "rejects axes closer than 45 degrees");
    require(taught.setAxes({0.0f, -15.0f}, {-20.0f, 3.0f}), "accepts small, skewed axes");
    require(taught.calibrate(0.0f, 0.0f), "calibrates the taught driver");
    require(taught.update(0.0f, -40.0f).speed == 100, "taught forward");
    require(taught.update(0.0f, 30.0f).speed == -100, "backward is the opposite of forward, never recorded");
    require(taught.update(-30.0f, 0.0f).turn > 0, "taught right");
    require(taught.update(30.0f, 0.0f).turn < 0, "left is the opposite of right, never recorded");
    require(taught.isNeutral(2.0f, -2.0f), "small tilts stay neutral");
    taught.resetAxes();
    require(taught.update(40.0f, 0.0f).speed == 100, "reset axes use pitch for forward");

    TiltDriver bad_limits({10.0f, 8.0f, 20.0f, 25.0f});
    require(!bad_limits.calibrate(0.0f, 0.0f), "rejects full scale inside the deadzone");
    require(same(bad_limits.update(50.0f, 0.0f), 0, 0), "invalid limits stay stopped");

    std::cout << "Gesture tests passed\n";
}
