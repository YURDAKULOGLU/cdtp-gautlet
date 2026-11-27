#include "gesture.h"

#include <cstdlib>
#include <iostream>
#include <limits>

using cdtp::Direction;
using cdtp::GestureClassifier;

void require(bool condition, const char* description) {
    if (!condition) {
        std::cerr << "FAIL: " << description << '\n';
        std::exit(EXIT_FAILURE);
    }
}

int main() {
    GestureClassifier detector;
    require(detector.update(55.0f, 0.0f) == Direction::Stop, "waits for calibration");
    require(detector.calibrate(10.0f, -5.0f), "calibrates an offset neutral pose");
    require(detector.update(10.0f, -5.0f) == Direction::Stop, "neutral stays stopped");
    require(detector.update(27.0f, -5.0f) == Direction::Stop, "below entry threshold");
    require(detector.update(28.0f, -5.0f) == Direction::Forward, "at entry threshold");
    require(detector.update(22.0f, -45.0f) == Direction::Forward, "holds direction at exit threshold");
    require(detector.update(21.0f, -45.0f) == Direction::Left, "releases to dominant axis");
    require(detector.update(10.0f, 15.0f) == Direction::Right, "direction can reverse in one sample");
    require(detector.update(-10.0f, -5.0f) == Direction::Backward, "negative pitch moves back");
    require(detector.update(10.0f, -5.0f) == Direction::Stop, "return to neutral stops");
    require(detector.update(30.0f, 15.0f) == Direction::Forward, "pitch wins a diagonal tie");
    detector.resetDirection();
    require(detector.update(25.0f, -5.0f) == Direction::Stop, "drops hysteresis after a rejected sample");
    require(detector.update(30.0f, -5.0f) == Direction::Forward, "keeps neutral after a rejected sample");

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    require(detector.update(nan, -5.0f) == Direction::Stop, "invalid pitch stops");
    require(detector.update(25.0f, -5.0f) == Direction::Stop, "clears active hysteresis on invalid data");
    require(detector.update(10.0f, inf) == Direction::Stop, "invalid roll stops");
    require(!detector.calibrate(10.0f, inf), "rejects invalid calibration");
    require(detector.update(55.0f, -5.0f) == Direction::Stop, "invalid calibration clears neutral");
    require(detector.calibrate(179.0f, -179.0f), "calibrates near the angle boundary");
    require(detector.update(-179.0f, 179.0f) == Direction::Stop, "wraparound does not create a gesture");
    require(detector.update(-160.0f, 181.0f) == Direction::Forward, "wraps a positive pitch gesture");
    require(detector.update(539.0f, -161.0f) == Direction::Right, "recognizes full-angle equivalents");

    GestureClassifier wider_thresholds(25.0f, 15.0f);
    require(wider_thresholds.calibrate(0.0f, 0.0f), "accepts configurable thresholds");
    require(wider_thresholds.update(22.0f, 0.0f) == Direction::Stop, "applies configured entry");
    require(wider_thresholds.update(25.0f, 0.0f) == Direction::Forward, "enters at configured boundary");
    require(wider_thresholds.update(14.0f, 0.0f) == Direction::Stop, "applies configured exit");

    cdtp::DirectionMap taught;
    require(!taught.complete(), "starts without taught directions");
    require(!taught.add(Direction::Forward, {0, 10}), "rejects a tilt close to neutral");
    require(taught.add(Direction::Forward, {0, -30}), "teaches forward on a different axis");
    require(!taught.add(Direction::Backward, {8, -30}), "rejects similar directions");
    require(taught.add(Direction::Backward, {0, 30}), "accepts an opposite direction");
    require(taught.add(Direction::Right, {-30, 0}), "teaches right");
    require(taught.add(Direction::Left, {30, 0}) && taught.complete(), "completes all four directions");
    detector.calibrate(10.0f, -5.0f);
    detector.setDirectionMap(taught);
    require(detector.isNeutral(10.0f, -5.0f), "recognizes the taught neutral");
    require(detector.update(10.0f, -30.0f) == Direction::Forward, "uses taught forward");
    require(detector.update(10.0f, 20.0f) == Direction::Backward, "uses taught backward");
    require(detector.update(-15.0f, -5.0f) == Direction::Right, "uses taught right");
    require(detector.update(35.0f, -5.0f) == Direction::Left, "uses taught left");
    require(detector.update(10.0f, -5.0f) == Direction::Stop, "stops in taught neutral");

    GestureClassifier invalid_thresholds(15.0f, 18.0f);
    require(!invalid_thresholds.calibrate(0.0f, 0.0f), "rejects inverted thresholds");
    require(invalid_thresholds.update(50.0f, 0.0f) == Direction::Stop, "invalid thresholds stay stopped");

    std::cout << "Gesture tests passed\n";
}
