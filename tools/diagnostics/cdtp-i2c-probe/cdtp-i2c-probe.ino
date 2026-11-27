#include <Arduino.h>
#include <Wire.h>

constexpr int sda = 5;
constexpr int scl = 7;

void checkIdle() {
  pinMode(sda, INPUT_PULLDOWN);
  pinMode(scl, INPUT_PULLDOWN);
  delay(4);
  Serial.printf("Against weak pulldown SDA=%d SCL=%d\n", digitalRead(sda), digitalRead(scl));
  pinMode(sda, INPUT_PULLUP);
  pinMode(scl, INPUT_PULLUP);
  delay(4);
  Serial.printf("With weak pullup SDA=%d SCL=%d\n", digitalRead(sda), digitalRead(scl));
}

void probe(uint32_t hz) {
  if (!Wire.begin(sda, scl, hz)) {
    Serial.printf("%lu Hz begin failed\n", static_cast<unsigned long>(hz));
    return;
  }
  Wire.setTimeOut(18);
  for (uint8_t addr = 0x68; addr <= 0x69; ++addr) {
    Wire.beginTransmission(addr);
    const uint8_t result = Wire.endTransmission();
    Serial.printf("%lu Hz 0x%02X result=%u\n", static_cast<unsigned long>(hz), addr, result);
    if (result == 0) {
      Wire.beginTransmission(addr);
      Wire.write(0x75);
      if (Wire.endTransmission(false) == 0 && Wire.requestFrom(addr, static_cast<size_t>(1)) == 1) {
        Serial.printf("WHO_AM_I=0x%02X\n", Wire.read());
      }
    }
  }
  Wire.end();
}

void setup() { Serial.begin(115200); }

void loop() {
  if (Serial.read() == 'i') {
    checkIdle();
    probe(10000);
    probe(50000);
    probe(100000);
    Serial.println("DIAGNOSTIC DONE");
  }
}

