#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <math.h>
#include <string.h>

#include <gesture.h>
#include <protocol.h>
#include "config.h"

namespace {

#ifndef CDTP_USB_SIMULATOR
#define CDTP_USB_SIMULATOR 0
#endif

#ifndef CDTP_USB_BUTTON_GPIO2
#define CDTP_USB_BUTTON_GPIO2 0
#endif

constexpr bool kUsbSimulator = CDTP_USB_SIMULATOR != 0;
constexpr bool kUsbButtonGpio2 = CDTP_USB_BUTTON_GPIO2 != 0;
constexpr int kUsbButtonReturnPin = 2;
static_assert(!kUsbButtonGpio2 || kUsbSimulator, "GPIO2 button return is for USB bench tests");

constexpr uint8_t kWhoAmI = 0x75;
constexpr uint8_t kMpu6500Identity = 0x70;
constexpr uint8_t kPowerManagement = 0x6B;
constexpr uint8_t kAccelConfig = 0x1C;
constexpr uint8_t kAccelOutput = 0x3B;
constexpr uint8_t kAccelBytes = 6;
constexpr unsigned kCalibrationSamples = 25;
constexpr uint32_t kCalibrationTimeoutMs = 6000;
constexpr unsigned kConsecutiveI2cFailures = 5;
constexpr uint32_t kButtonDebounceMs = 30;
constexpr float kStationaryToleranceDegrees = 4.0f;
constexpr float kRadiansToDegrees = 57.2957795f;

static_assert(config::kChannel >= 1 && config::kChannel <= 13, "Set a valid Wi-Fi channel");
static_assert(config::kPitchSign == 1 || config::kPitchSign == -1, "Set kPitchSign to +/-1");
static_assert(config::kRollSign == 1 || config::kRollSign == -1, "Set kRollSign to +/-1");

cdtp::GestureClassifier classifier(config::kEnterDegrees, config::kExitDegrees);
bool radioReady = false;
bool i2cReady = false;
bool imuReady = false;
bool calibrating = false;
bool calibrated = false;
bool waitForNeutral = false;
using cdtp::TeachingStatus;
TeachingStatus teachingStatus = TeachingStatus::Inactive;
unsigned teachingStep = 0;
cdtp::Tilt taughtNeutral{};
cdtp::Tilt taughtOffsets[4]{};
cdtp::DirectionMap draftDirections;
constexpr char kMappingNamespace[] = "cdtp-gestures";
constexpr char kMappingKey[] = "directions-v1";
enum class SampleStatus { Valid, Motion, I2cFailure };
unsigned i2cFailures = 0;
uint32_t calibrationStartedMs = 0;
unsigned calibrationCount = 0;
float pitchReference = 0.0f;
float rollReference = 0.0f;
float pitchSum = 0.0f;
float rollSum = 0.0f;
uint32_t sequence = 0;
uint32_t lastSampleMs = 0;
bool lastButtonReading = false;
bool buttonPressed = false;
uint32_t lastButtonChangeMs = 0;

bool readRegisters(uint8_t start, uint8_t* data, uint8_t size) {
  Wire.beginTransmission(config::kImuAddress);
  Wire.write(start);
  if (Wire.endTransmission(false) != 0) {
    return false;
  }

  if (Wire.requestFrom(config::kImuAddress, size) != size) {
    return false;
  }

  for (uint8_t i = 0; i < size; ++i) {
    data[i] = Wire.read();
  }
  return true;
}

bool writeRegister(uint8_t address, uint8_t value) {
  Wire.beginTransmission(config::kImuAddress);
  Wire.write(address);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool initializeImu() {
  uint8_t identity = 0;
  return i2cReady && readRegisters(kWhoAmI, &identity, 1) &&
         ((identity & 0x7E) == 0x68 || identity == kMpu6500Identity) &&
         writeRegister(kPowerManagement, 0x01) &&
         writeRegister(kAccelConfig, 0x00);
}

float accelG(uint8_t high, uint8_t low) {
  const uint16_t value = (static_cast<uint16_t>(high) << 8) | low;
  return static_cast<int16_t>(value) / 16384.0f;
}

SampleStatus readAngles(float& pitch, float& roll) {
  uint8_t data[kAccelBytes];
  if (!readRegisters(kAccelOutput, data, sizeof(data))) {
    return SampleStatus::I2cFailure;
  }

  const float x = accelG(data[0], data[1]);
  const float y = accelG(data[2], data[3]);
  const float z = accelG(data[4], data[5]);
  const float magnitude = sqrtf(x * x + y * y + z * z);
  if (magnitude < 0.75f || magnitude > 1.25f) {
    return SampleStatus::Motion;
  }

  const float sensorPitch = atan2f(-x, hypotf(y, z)) * kRadiansToDegrees;
  const float sensorRoll = atan2f(y, z) * kRadiansToDegrees;
  pitch = config::kPitchSign * (config::kSwapPitchRoll ? sensorRoll : sensorPitch);
  roll = config::kRollSign * (config::kSwapPitchRoll ? sensorPitch : sensorRoll);
  return SampleStatus::Valid;
}

float angularOffset(float angle, float reference) {
  return remainderf(angle - reference, 360.0f);
}

void resetCalibrationSamples() {
  calibrationCount = 0;
  pitchSum = 0.0f;
  rollSum = 0.0f;
}

bool teachingActive() {
  return teachingStatus != TeachingStatus::Inactive && teachingStatus != TeachingStatus::Done;
}

void loadDirections() {
  Preferences prefs;
  cdtp::Tilt offsets[4]{};
  if (!prefs.begin(kMappingNamespace, true) || prefs.getBytesLength(kMappingKey) != sizeof(offsets) ||
      prefs.getBytes(kMappingKey, offsets, sizeof(offsets)) != sizeof(offsets)) return;
  cdtp::DirectionMap mapping;
  for (unsigned i = 0; i < 4; ++i) {
    if (!mapping.add(cdtp::kTeachingOrder[i + 1], offsets[i])) return;
  }
  classifier.setDirectionMap(mapping);
}

void beginCapture() {
  i2cFailures = 0;
  resetCalibrationSamples();
  imuReady = initializeImu();
  calibrating = imuReady;
  calibrationStartedMs = millis();
}

void startCalibration() {
  teachingStatus = TeachingStatus::Inactive;
  teachingStep = 0;
  calibrated = false;
  waitForNeutral = false;
  beginCapture();
  Serial.println(imuReady ? "Hold still in neutral." : "IMU unavailable. Check I2C and retry calibration.");
}

void teachCommand(int key) {
  if (key == 't') {
    calibrating = false;
    teachingStep = 0;
    draftDirections = {};
    teachingStatus = TeachingStatus::Waiting;
    classifier.resetDirection();
  } else if (key == 'n' && teachingActive() && !calibrating) {
    beginCapture();
    teachingStatus = imuReady ? TeachingStatus::Capturing : TeachingStatus::RetryImu;
  } else if (key == 'x' && teachingActive()) {
    calibrating = false;
    teachingStep = 0;
    teachingStatus = TeachingStatus::Inactive;
    waitForNeutral = calibrated;
  }
}

void finishTaughtPose(cdtp::Tilt pose) {
  if (teachingStep == 0) {
    taughtNeutral = pose;
  } else {
    const cdtp::Tilt offset{angularOffset(pose.pitch, taughtNeutral.pitch),
                            angularOffset(pose.roll, taughtNeutral.roll)};
    if (!draftDirections.add(cdtp::kTeachingOrder[teachingStep], offset)) {
      teachingStatus = TeachingStatus::RetryPose;
      return;
    }
    taughtOffsets[teachingStep - 1] = offset;
  }
  if (teachingStep + 1 < cdtp::kTeachingSteps) {
    ++teachingStep;
    teachingStatus = TeachingStatus::Waiting;
    return;
  }
  Preferences prefs;
  if (!prefs.begin(kMappingNamespace, false) ||
      prefs.putBytes(kMappingKey, taughtOffsets, sizeof(taughtOffsets)) != sizeof(taughtOffsets)) {
    teachingStatus = TeachingStatus::RetrySave;
    return;
  }
  calibrated = classifier.calibrate(taughtNeutral.pitch, taughtNeutral.roll);
  classifier.setDirectionMap(draftDirections);
  waitForNeutral = calibrated;
  teachingStep = cdtp::kTeachingSteps;
  teachingStatus = TeachingStatus::Done;
}

void checkCalibrationButton(uint32_t now) {
  const bool reading = digitalRead(config::kCalibrationButtonPin) == LOW;
  if (reading != lastButtonReading) {
    lastButtonReading = reading;
    lastButtonChangeMs = now;
  }
  if (reading != buttonPressed && now - lastButtonChangeMs >= kButtonDebounceMs) {
    buttonPressed = reading;
    if (buttonPressed) {
      startCalibration();
    }
  }
}

void collectNeutral(float pitch, float roll) {
  if (calibrationCount == 0) {
    pitchReference = pitch;
    rollReference = roll;
  }

  const float pitchOffset = angularOffset(pitch, pitchReference);
  const float rollOffset = angularOffset(roll, rollReference);
  if (fabsf(pitchOffset) > kStationaryToleranceDegrees ||
      fabsf(rollOffset) > kStationaryToleranceDegrees) {
    resetCalibrationSamples();
    return;
  }

  pitchSum += pitchOffset;
  rollSum += rollOffset;
  if (++calibrationCount == kCalibrationSamples) {
    const cdtp::Tilt pose{remainderf(pitchReference + pitchSum / kCalibrationSamples, 360.0f),
                          remainderf(rollReference + rollSum / kCalibrationSamples, 360.0f)};
    calibrating = false;
    if (teachingActive()) {
      finishTaughtPose(pose);
    } else {
      calibrated = classifier.calibrate(pose.pitch, pose.roll);
      Serial.println(calibrated ? "Neutral calibrated." : "Calibration failed. Try again.");
    }
  }
}

bool initializeRadio() {
  if (!WiFi.mode(WIFI_STA)) {
    Serial.println("Could not start Wi-Fi station.");
    return false;
  }

  Serial.print("Transmitter STA MAC: ");
  Serial.println(WiFi.macAddress());
  const uint8_t unsetMac[6] = {};
  if (memcmp(config::kPeerMac, unsetMac, sizeof(unsetMac)) == 0 ||
      (config::kPeerMac[0] & 1) != 0) {
    Serial.println("Set the receiver STA MAC in config.h.");
    return false;
  }

  if (esp_wifi_set_channel(config::kChannel, WIFI_SECOND_CHAN_NONE) != ESP_OK ||
      esp_now_init() != ESP_OK) {
    Serial.println("Could not start ESP-NOW.");
    return false;
  }

  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, config::kPeerMac, sizeof(peer.peer_addr));
  peer.channel = config::kChannel;
  peer.ifidx = WIFI_IF_STA;
  if (esp_now_add_peer(&peer) != ESP_OK) {
    Serial.println("Could not add the receiver as an ESP-NOW peer.");
    return false;
  }
  return true;
}

}  // namespace

void setup() {
  Serial.begin(115200);
  loadDirections();
  if (kUsbButtonGpio2) {
    // GPIO2 is sampled during reset. Drive it low only after the firmware starts.
    pinMode(kUsbButtonReturnPin, OUTPUT_OPEN_DRAIN);
    digitalWrite(kUsbButtonReturnPin, LOW);
  }
  pinMode(config::kCalibrationButtonPin, INPUT_PULLUP);
  buttonPressed = lastButtonReading = digitalRead(config::kCalibrationButtonPin) == LOW;
  radioReady = !kUsbSimulator && initializeRadio();
  i2cReady = Wire.begin(config::kSdaPin, config::kSclPin, 100000);
  if (i2cReady) {
    Wire.setTimeOut(15);
  }
  if (kUsbSimulator) {
    imuReady = initializeImu();
  }
  Serial.println("Hold the glove neutral and press the calibration button or send c over serial.");
}

void loop() {
  while (Serial.available() > 0) {
    const int key = Serial.read();
    if (key == 'c' || key == 'C') {
      startCalibration();
    } else if (kUsbSimulator) {
      teachCommand(key);
    }
  }

  checkCalibrationButton(millis());
  const uint32_t now = millis();
  if (now - lastSampleMs < cdtp::kSendIntervalMs) {
    return;
  }
  lastSampleMs = now;

  cdtp::Direction direction = cdtp::Direction::Stop;
  float pitch = 0.0f;
  float roll = 0.0f;
  bool sampleValid = false;
  if (calibrating && now - calibrationStartedMs >= kCalibrationTimeoutMs) {
    calibrating = false;
    if (teachingActive()) {
      teachingStatus = TeachingStatus::RetryStill;
    } else {
      Serial.println("Could not find a stable neutral pose. Hold still and retry calibration.");
    }
  }
  if (imuReady && (kUsbSimulator || calibrating || calibrated)) {
    const SampleStatus sample = readAngles(pitch, roll);
    sampleValid = sample == SampleStatus::Valid;
    if (sample == SampleStatus::I2cFailure && (calibrating || calibrated)) {
      ++i2cFailures;
    } else {
      i2cFailures = 0;
    }
    if (i2cFailures >= kConsecutiveI2cFailures) {
      calibrating = false;
      calibrated = false;
      if (teachingActive()) {
        teachingStatus = TeachingStatus::RetryImu;
      } else {
        Serial.println("IMU communication lost. Check wiring and retry calibration.");
      }
    }

    if (!sampleValid) {
      // A rejected sample stops motion. Brief acceleration does not erase neutral.
      classifier.resetDirection();
      if (calibrating) {
        resetCalibrationSamples();
      }
    } else if (calibrating) {
      collectNeutral(pitch, roll);
    } else if (calibrated && !teachingActive()) {
      if (waitForNeutral) {
        waitForNeutral = !classifier.isNeutral(pitch, roll);
      } else {
        direction = classifier.update(pitch, roll);
      }
    }
  }

  if (kUsbSimulator) {
    // Separate bench-test profile. The serial stream has no radio dependency.
    // Sample state 0 = invalid, 1 = uncalibrated, 2 = ready.
    const unsigned sampleState = !sampleValid ? 0 : calibrated && !teachingActive() ? 2 : 1;
    static uint32_t lastTeachingReport = 0;
    static unsigned reportedStep = cdtp::kTeachingSteps + 1;
    static auto reportedStatus = TeachingStatus::Inactive;
    if (reportedStep != teachingStep || reportedStatus != teachingStatus || now - lastTeachingReport >= 400) {
      Serial.printf("CDTPCAL,%u,%u\n", teachingStep, static_cast<unsigned>(teachingStatus));
      reportedStep = teachingStep;
      reportedStatus = teachingStatus;
      lastTeachingReport = now;
    }
    Serial.printf("CDTP1,%lu,%u,%.2f,%.2f,%u\n",
                  static_cast<unsigned long>(sequence++), sampleState,
                  sampleValid ? pitch : 0.0f, sampleValid ? roll : 0.0f,
                  static_cast<unsigned>(direction));
  }
  if (radioReady) {
    uint8_t payload[cdtp::kPacketSize];
    const cdtp::CommandFrame frame = {static_cast<uint8_t>(direction), sequence++, now};
    cdtp::encodeFrame(frame, payload);
    esp_now_send(config::kPeerMac, payload, sizeof(payload));
  }
}
