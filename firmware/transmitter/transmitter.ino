#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_arduino_version.h>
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
// Accelerometer (6), temperature (2) and gyroscope (6) in one read.
constexpr uint8_t kImuBytes = 14;
constexpr uint8_t kFilterConfig = 0x1A;  // 3 = about 41 Hz low-pass.
constexpr uint8_t kGyroConfig = 0x1B;
constexpr float kAccelCountsPerG = 16384.0f;
constexpr float kGyroCountsPerDps = 65.5f;
constexpr uint32_t kFuseIntervalUs = 10000;
constexpr unsigned kCalibrationSamples = 25;
constexpr uint32_t kCalibrationTimeoutMs = 6000;
constexpr unsigned kConsecutiveI2cFailures = 5;
constexpr uint32_t kButtonDebounceMs = 30;
constexpr uint32_t kLongPressMs = 2000;
constexpr float kStationaryToleranceDegrees = 4.0f;
constexpr float kRadiansToDegrees = 57.2957795f;

static_assert(config::kChannel >= 1 && config::kChannel <= 13, "Set a valid Wi-Fi channel");
static_assert(config::kPitchSign == 1 || config::kPitchSign == -1, "Set kPitchSign to +/-1");
static_assert(config::kRollSign == 1 || config::kRollSign == -1, "Set kRollSign to +/-1");

cdtp::TiltDriver driver({config::kDeadzoneDegrees, config::kFullForwardDegrees,
                          config::kFullBackwardDegrees, config::kFullTurnDegrees});
bool radioReady = false;
bool i2cReady = false;
bool imuReady = false;
bool calibrating = false;
bool calibrated = false;
bool waitForNeutral = false;
bool sensorFault = false;
using cdtp::TeachingStatus;
TeachingStatus teachingStatus = TeachingStatus::Inactive;
unsigned teachingStep = 0;
cdtp::Tilt taughtNeutral{};
cdtp::Tilt taughtForward{};
constexpr char kMappingNamespace[] = "cdtp-gestures";
// Unit forward and right axes. "directions-v1" held four taught directions.
constexpr char kMappingKey[] = "axes-v2";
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

bool rawOutput = false;

// Orientation in the sensor frame, fused from gyroscope and accelerometer.
// The gyroscope carries the angle through hand motion; the accelerometer pulls
// it back toward gravity whenever the glove is not accelerating.
bool fusionPrimed = false;
bool lastReadOk = false;
float sensorPitch = 0.0f;
float sensorRoll = 0.0f;
uint32_t lastFuseUs = 0;

bool initializeImu() {
  uint8_t identity = 0;
  fusionPrimed = false;
  lastReadOk = false;
  return i2cReady && readRegisters(kWhoAmI, &identity, 1) &&
         ((identity & 0x7E) == 0x68 || identity == kMpu6500Identity) &&
         writeRegister(kPowerManagement, 0x01) && writeRegister(kFilterConfig, 0x03) &&
         writeRegister(kAccelConfig, 0x00) &&   // +/-2 g, 16384 counts per g.
         writeRegister(kGyroConfig, 0x08);      // +/-500 deg/s, 65.5 counts per deg/s.
}

float rawWord(uint8_t high, uint8_t low) {
  const uint16_t value = (static_cast<uint16_t>(high) << 8) | low;
  return static_cast<int16_t>(value);
}

float wrapDegrees(float angle) { return remainderf(angle, 360.0f); }

// One fusion step. Called every kFuseIntervalUs.
void fuse(uint32_t nowUs) {
  const float dt = fminf((nowUs - lastFuseUs) * 1e-6f, 0.05f);
  lastFuseUs = nowUs;
  uint8_t data[kImuBytes];
  lastReadOk = readRegisters(kAccelOutput, data, sizeof(data));
  if (!lastReadOk) {
    return;
  }

  float accel[3];
  float gyro[3];
  for (int axis = 0; axis < 3; ++axis) {
    const float accelRaw = rawWord(data[2 * axis], data[2 * axis + 1]);
    accel[axis] = (accelRaw - config::kAccelOffsetCounts[axis]) / kAccelCountsPerG;
    gyro[axis] = rawWord(data[8 + 2 * axis], data[9 + 2 * axis]) / kGyroCountsPerDps -
                 config::kGyroBiasDps[axis];
  }
  const float magnitude = sqrtf(accel[0] * accel[0] + accel[1] * accel[1] + accel[2] * accel[2]);
  // Gravity alone reads 1 g. Outside this band the hand is accelerating and
  // the accelerometer says nothing reliable about tilt.
  const bool accelTrusted = magnitude > 0.85f && magnitude < 1.15f;
  const float accelPitch = atan2f(-accel[0], hypotf(accel[1], accel[2])) * kRadiansToDegrees;
  const float accelRoll = atan2f(accel[1], accel[2]) * kRadiansToDegrees;

  static unsigned rawDivider = 0;
  if (rawOutput && ++rawDivider % 4 == 0) {
    // Diagnostic only: the PC simulator treats these lines as invalid frames.
    // Raw accel x,y,z counts, corrected |g|, gyro x,y,z in deg/s, fused pitch, roll.
    Serial.printf("CDTPRAW,%.0f,%.0f,%.0f,%.3f,%.1f,%.1f,%.1f,%.1f,%.1f\n", rawWord(data[0], data[1]),
                  rawWord(data[2], data[3]), rawWord(data[4], data[5]), magnitude, gyro[0], gyro[1],
                  gyro[2], sensorPitch, sensorRoll);
  }

  if (!fusionPrimed) {
    if (accelTrusted) {
      sensorPitch = accelPitch;
      sensorRoll = accelRoll;
      fusionPrimed = true;
    }
    return;
  }
  // Near level, roll turns about the sensor X axis and pitch about Y.
  sensorRoll = wrapDegrees(sensorRoll + gyro[0] * dt);
  sensorPitch = wrapDegrees(sensorPitch + gyro[1] * dt);
  if (accelTrusted) {
    const float blend = dt / (config::kFusionSeconds + dt);
    sensorRoll = wrapDegrees(sensorRoll + blend * wrapDegrees(accelRoll - sensorRoll));
    sensorPitch = wrapDegrees(sensorPitch + blend * wrapDegrees(accelPitch - sensorPitch));
  }
}

// Latest fused angles in the glove frame. Motion means the filter has not yet
// seen a still moment to start from.
SampleStatus readAngles(float& pitch, float& roll) {
  if (!lastReadOk) {
    return SampleStatus::I2cFailure;
  }
  if (!fusionPrimed) {
    return SampleStatus::Motion;
  }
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

// Stored unit vectors are scaled back up to pass the minimum-tilt check.
void loadDirections() {
  Preferences prefs;
  cdtp::Tilt axes[2]{};
  if (!prefs.begin(kMappingNamespace, true) || prefs.getBytesLength(kMappingKey) != sizeof(axes) ||
      prefs.getBytes(kMappingKey, axes, sizeof(axes)) != sizeof(axes)) return;
  constexpr float kLength = 45.0f;
  driver.setAxes({axes[0].pitch * kLength, axes[0].roll * kLength},
                 {axes[1].pitch * kLength, axes[1].roll * kLength});
}

void beginCapture() {
  i2cFailures = 0;
  resetCalibrationSamples();
  imuReady = initializeImu();
  sensorFault = !imuReady;
  calibrating = imuReady;
  calibrationStartedMs = millis();
}

// Normal use. Red 4 Hz: sensor fault. Red steady: measuring neutral, hold still.
// Red 1 Hz: waiting for neutral calibration. Green: ready, DUR.
// Yellow (red + green): the glove is commanding motion.
// Teaching. The colour names the pose wanted next: red = DUR, green = ILERI,
// yellow = SAG. Blinking 2 Hz: waiting for a press. Steady: measuring, hold still.
// Red and green alternating: the pose was rejected, press to record it again.
void updateLeds(uint32_t now, cdtp::Drive drive) {
  bool red = false;
  bool green = false;
  if (sensorFault) {
    red = (now / 125) % 2 == 0;
  } else if (teachingActive()) {
    const bool retry = teachingStatus != TeachingStatus::Waiting && teachingStatus != TeachingStatus::Capturing;
    if (retry) {
      red = (now / 125) % 2 == 0;
      green = !red;
    } else {
      const bool lit = teachingStatus == TeachingStatus::Capturing || (now / 250) % 2 == 0;
      red = lit && teachingStep != 1;
      green = lit && teachingStep != 0;
    }
  } else if (calibrating) {
    red = true;
  } else if (!calibrated) {
    red = (now / 500) % 2 == 0;
  } else {
    green = true;
    red = drive.speed != 0 || drive.turn != 0;
  }
  digitalWrite(config::kRedLedPin, red ? HIGH : LOW);
  digitalWrite(config::kGreenLedPin, green ? HIGH : LOW);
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
    teachingStatus = TeachingStatus::Waiting;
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
  const cdtp::Tilt offset{angularOffset(pose.pitch, taughtNeutral.pitch),
                          angularOffset(pose.roll, taughtNeutral.roll)};
  cdtp::TiltDriver draft;
  if (teachingStep == 0) {
    taughtNeutral = pose;
  } else if (teachingStep == 1) {
    // Forward alone: check its length now so a weak tilt is retried at once.
    if (hypotf(offset.pitch, offset.roll) < cdtp::kMinimumTaughtTilt) {
      teachingStatus = TeachingStatus::RetryPose;
      return;
    }
    taughtForward = offset;
  } else if (!draft.setAxes(taughtForward, offset)) {
    // Right is too small or too close to forward.
    teachingStatus = TeachingStatus::RetryPose;
    return;
  }
  if (teachingStep + 1 < cdtp::kTeachingSteps) {
    ++teachingStep;
    teachingStatus = TeachingStatus::Waiting;
    return;
  }
  const cdtp::Tilt axes[2] = {draft.forwardAxis(), draft.rightAxis()};
  Preferences prefs;
  if (!prefs.begin(kMappingNamespace, false) ||
      prefs.putBytes(kMappingKey, axes, sizeof(axes)) != sizeof(axes)) {
    teachingStatus = TeachingStatus::RetrySave;
    return;
  }
  calibrated = driver.calibrate(taughtNeutral.pitch, taughtNeutral.roll);
  driver.setAxes(taughtForward, offset);
  waitForNeutral = calibrated;
  teachingStep = cdtp::kTeachingSteps;
  teachingStatus = TeachingStatus::Done;
}

// One button runs the glove without a PC.
// Short press: calibrate neutral, or record the pose while teaching.
// Held kLongPressMs: start teaching DUR, ILERI, SAG. Holding again cancels.
void checkCalibrationButton(uint32_t now) {
  static uint32_t pressedAtMs = 0;
  static bool longPressHandled = false;
  const bool reading = digitalRead(config::kCalibrationButtonPin) == LOW;
  if (reading != lastButtonReading) {
    lastButtonReading = reading;
    lastButtonChangeMs = now;
  }
  if (reading != buttonPressed && now - lastButtonChangeMs >= kButtonDebounceMs) {
    buttonPressed = reading;
    if (buttonPressed) {
      pressedAtMs = now;
      longPressHandled = false;
    } else if (!longPressHandled) {
      if (teachingActive()) {
        teachCommand('n');
      } else {
        startCalibration();
      }
    }
  }
  if (buttonPressed && !longPressHandled && now - pressedAtMs >= kLongPressMs) {
    longPressHandled = true;
    teachCommand(teachingActive() ? 'x' : 't');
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
      calibrated = driver.calibrate(pose.pitch, pose.roll);
      Serial.println(calibrated ? "Neutral calibrated." : "Calibration failed. Try again.");
    }
  }
}

// Link health, printed every 2 s in the radio profile.
volatile uint32_t framesDelivered = 0;
volatile uint32_t framesFailed = 0;

#if ESP_ARDUINO_VERSION_MAJOR >= 3 && ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 3, 0)
void onSent(const wifi_tx_info_t*, esp_now_send_status_t status) {
#else
void onSent(const uint8_t*, esp_now_send_status_t status) {
#endif
  if (status == ESP_NOW_SEND_SUCCESS) {
    framesDelivered = framesDelivered + 1;
  } else {
    framesFailed = framesFailed + 1;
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

  // SuperMini boards transmit poorly at full power; a lower setting links reliably.
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  if (esp_wifi_set_channel(config::kChannel, WIFI_SECOND_CHAN_NONE) != ESP_OK ||
      esp_now_init() != ESP_OK || esp_now_register_send_cb(onSent) != ESP_OK) {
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
  pinMode(config::kRedLedPin, OUTPUT);
  pinMode(config::kGreenLedPin, OUTPUT);
  buttonPressed = lastButtonReading = digitalRead(config::kCalibrationButtonPin) == LOW;
  radioReady = !kUsbSimulator && initializeRadio();
  i2cReady = Wire.begin(config::kSdaPin, config::kSclPin, 100000);
  if (i2cReady) {
    Wire.setTimeOut(15);
  }
  if (kUsbSimulator) {
    imuReady = initializeImu();
    sensorFault = !imuReady;
  }
  Serial.println("Hold the glove neutral and press the calibration button or send c over serial.");
}

void loop() {
  while (Serial.available() > 0) {
    const int key = Serial.read();
    if (key == 'c' || key == 'C') {
      startCalibration();
    } else if (key == 'r') {
      rawOutput = !rawOutput;
    } else if (kUsbSimulator) {
      teachCommand(key);
    }
  }

  const uint32_t nowUs = micros();
  if (imuReady && nowUs - lastFuseUs >= kFuseIntervalUs) {
    fuse(nowUs);
  }

  checkCalibrationButton(millis());
  const uint32_t now = millis();
  if (now - lastSampleMs < cdtp::kSendIntervalMs) {
    return;
  }
  lastSampleMs = now;

  cdtp::Drive drive{0, 0};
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
      sensorFault = true;
      if (teachingActive()) {
        teachingStatus = TeachingStatus::RetryImu;
      } else {
        Serial.println("IMU communication lost. Check wiring and retry calibration.");
      }
    }

    // A rejected sample leaves the drive at zero. Brief acceleration does not
    // erase neutral, and a capture skips the sample instead of starting over.
    if (sampleValid && calibrating) {
      collectNeutral(pitch, roll);
    } else if (sampleValid && calibrated && !teachingActive()) {
      if (waitForNeutral) {
        waitForNeutral = !driver.isNeutral(pitch, roll);
      } else {
        drive = driver.update(pitch, roll);
      }
    }
  }
  // Hold the last good drive across a short run of rejected samples.
  static cdtp::Drive goodDrive{0, 0};
  static float goodPitch = 0.0f;
  static float goodRoll = 0.0f;
  static uint32_t goodMs = 0;
  bool held = false;
  const bool driving = calibrated && !calibrating && !teachingActive() && !waitForNeutral;
  if (sampleValid && driving) {
    goodDrive = drive;
    goodPitch = pitch;
    goodRoll = roll;
    goodMs = now;
  } else if (!sampleValid && driving && !sensorFault && now - goodMs <= config::kHoldRejectedMs &&
             (goodDrive.speed != 0 || goodDrive.turn != 0)) {
    drive = goodDrive;
    pitch = goodPitch;
    roll = goodRoll;
    held = true;
  } else {
    goodDrive = {0, 0};
  }
  updateLeds(now, drive);
  const auto direction = static_cast<uint8_t>(cdtp::TiltDriver::dominant(drive));

  if (kUsbSimulator) {
    // Separate bench-test profile. The serial stream has no radio dependency.
    // Sample state 0 = invalid, 1 = uncalibrated, 2 = ready,
    // 3 = rejected sample, last good drive held.
    const unsigned sampleState = held ? 3 : !sampleValid ? 0 : calibrated && !teachingActive() ? 2 : 1;
    static uint32_t lastTeachingReport = 0;
    static unsigned reportedStep = cdtp::kTeachingSteps + 1;
    static auto reportedStatus = TeachingStatus::Inactive;
    if (reportedStep != teachingStep || reportedStatus != teachingStatus || now - lastTeachingReport >= 400) {
      Serial.printf("CDTPCAL,%u,%u\n", teachingStep, static_cast<unsigned>(teachingStatus));
      reportedStep = teachingStep;
      reportedStatus = teachingStatus;
      lastTeachingReport = now;
    }
    // CDTP2,sequence,state,pitch,roll,command,speed,turn
    Serial.printf("CDTP2,%lu,%u,%.2f,%.2f,%u,%d,%d\n",
                  static_cast<unsigned long>(sequence++), sampleState,
                  sampleValid || held ? pitch : 0.0f, sampleValid || held ? roll : 0.0f,
                  static_cast<unsigned>(direction), drive.speed, drive.turn);
  }
  if (radioReady) {
    uint8_t payload[cdtp::kPacketSize];
    const cdtp::CommandFrame frame = {direction, drive.speed, drive.turn, sequence++, now};
    cdtp::encodeFrame(frame, payload);
    const esp_err_t queued = esp_now_send(config::kPeerMac, payload, sizeof(payload));
    static uint32_t lastLinkReportMs = 0;
    static uint32_t notQueued = 0;
    if (queued != ESP_OK) ++notQueued;
    if (now - lastLinkReportMs >= 2000) {
      lastLinkReportMs = now;
      uint8_t primary = 0;
      wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
      esp_wifi_get_channel(&primary, &second);
      Serial.printf("link delivered=%lu failed=%lu not_queued=%lu channel=%u\n",
                    static_cast<unsigned long>(framesDelivered), static_cast<unsigned long>(framesFailed),
                    static_cast<unsigned long>(notQueued), primary);
    }
  }
}
