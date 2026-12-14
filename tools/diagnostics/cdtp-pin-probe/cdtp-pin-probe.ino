// Finds what is wired to which GPIO on the ESP32-C3 SuperMini glove board.
// Serial commands (115200, newline-terminated):
//   s        electrical scan of every pin (pull-up / pull-down, ADC where available)
//   i        I2C search for the IMU over every pin pair
//   b        watch all pins for 8 s and report the ones a button pulls low
//   k        short test: drive each pin and report other pins that follow it
//   h<pin>   drive pin high   l<pin>  drive pin low   w<pin>  send a WS2812 colour cycle
//   x        release every pin
#include <Arduino.h>
#include <Wire.h>
#include <driver/gpio.h>

namespace {

// GPIO18/19 are USB. GPIO8 is the on-board LED, GPIO9 the BOOT button.
constexpr int kPins[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 20, 21};
constexpr size_t kPinCount = sizeof(kPins) / sizeof(kPins[0]);

void releaseAll() {
  for (int pin : kPins) {
    pinMode(pin, INPUT);
  }
}

bool hasAdc(int pin) { return pin >= 0 && pin <= 4; }

int millivolts(int pin, bool up) {
  analogReadMilliVolts(pin);  // Claims the pin for the ADC; pulls are re-applied below.
  gpio_set_pull_mode(static_cast<gpio_num_t>(pin), up ? GPIO_PULLUP_ONLY : GPIO_PULLDOWN_ONLY);
  delay(5);
  uint32_t sum = 0;
  for (int i = 0; i < 8; ++i) {
    sum += analogReadMilliVolts(pin);
  }
  return static_cast<int>(sum / 8);
}

void scan() {
  releaseAll();
  for (int pin : kPins) {
    pinMode(pin, INPUT_PULLDOWN);
    delay(5);
    const int down = digitalRead(pin);
    pinMode(pin, INPUT_PULLUP);
    delay(5);
    const int up = digitalRead(pin);
    Serial.printf("PIN,%d,down=%d,up=%d", pin, down, up);
    if (hasAdc(pin)) {
      const int mvUp = millivolts(pin, true);
      const int mvDown = millivolts(pin, false);
      Serial.printf(",mvUp=%d,mvDown=%d", mvUp, mvDown);
    }
    Serial.println();
    pinMode(pin, INPUT);
  }
  Serial.println("SCAN DONE");
}

void i2cSearch() {
  releaseAll();
  for (int sda : kPins) {
    for (int scl : kPins) {
      if (sda == scl) continue;
      if (!Wire.begin(sda, scl, 100000)) continue;
      Wire.setTimeOut(10);
      for (uint8_t addr = 0x68; addr <= 0x69; ++addr) {
        Wire.beginTransmission(addr);
        Wire.write(0x75);
        if (Wire.endTransmission(false) == 0 && Wire.requestFrom(addr, static_cast<size_t>(1)) == 1) {
          Serial.printf("I2C,sda=%d,scl=%d,addr=0x%02X,whoami=0x%02X\n", sda, scl, addr, Wire.read());
        }
      }
      Wire.end();
      pinMode(sda, INPUT);
      pinMode(scl, INPUT);
    }
  }
  Serial.println("I2C DONE");
}

void watchButtons() {
  bool idle[kPinCount];
  for (size_t i = 0; i < kPinCount; ++i) {
    pinMode(kPins[i], INPUT_PULLUP);
  }
  delay(10);
  for (size_t i = 0; i < kPinCount; ++i) {
    idle[i] = digitalRead(kPins[i]);
    Serial.printf("IDLE,%d,%d\n", kPins[i], idle[i]);
  }
  const uint32_t start = millis();
  while (millis() - start < 8000) {
    for (size_t i = 0; i < kPinCount; ++i) {
      const bool now = digitalRead(kPins[i]);
      if (now != idle[i]) {
        idle[i] = now;
        Serial.printf("CHANGE,%d,%d\n", kPins[i], now);
      }
    }
    delay(2);
  }
  releaseAll();
  Serial.println("WATCH DONE");
}

// Drives one pin at a time against weak pulls on all the others. A pin that
// follows the driver is bridged to it.
void shortTest() {
  for (int driver : kPins) {
    releaseAll();
    pinMode(driver, OUTPUT);
    for (int level = 0; level <= 1; ++level) {
      digitalWrite(driver, level);
      for (int other : kPins) {
        if (other == driver) continue;
        pinMode(other, level ? INPUT_PULLDOWN : INPUT_PULLUP);
      }
      delay(5);
      for (int other : kPins) {
        if (other == driver) continue;
        if (digitalRead(other) == level) {
          Serial.printf("FOLLOW,%d->%d,level=%d\n", driver, other, level);
        }
      }
    }
  }
  releaseAll();
  Serial.println("SHORT DONE");
}

// Raw accelerometer read on the glove's I2C pins (SDA 5, SCL 7, 0x68).
void accel() {
  releaseAll();
  Wire.begin(5, 7, 100000);
  Wire.setTimeOut(15);
  Wire.beginTransmission(0x68);
  Wire.write(0x6B);
  Wire.write(0x01);
  Serial.printf("WAKE,%u\n", Wire.endTransmission());
  Wire.beginTransmission(0x68);
  Wire.write(0x1C);
  Wire.write(0x00);
  Wire.endTransmission();
  delay(50);
  for (uint8_t reg : {static_cast<uint8_t>(0x1C), static_cast<uint8_t>(0x1D), static_cast<uint8_t>(0x75)}) {
    Wire.beginTransmission(0x68);
    Wire.write(reg);
    Wire.endTransmission(false);
    Wire.requestFrom(static_cast<uint8_t>(0x68), static_cast<size_t>(1));
    Serial.printf("REG,0x%02X=0x%02X\n", reg, Wire.read());
  }
  for (int n = 0; n < 10; ++n) {
    Wire.beginTransmission(0x68);
    Wire.write(0x3B);
    const uint8_t tx = Wire.endTransmission(false);
    const size_t got = Wire.requestFrom(static_cast<uint8_t>(0x68), static_cast<size_t>(6));
    int16_t v[3] = {};
    for (size_t i = 0; i < 3 && got == 6; ++i) {
      v[i] = static_cast<int16_t>((Wire.read() << 8) | Wire.read());
    }
    const float x = v[0] / 16384.0f, y = v[1] / 16384.0f, z = v[2] / 16384.0f;
    Serial.printf("ACC,tx=%u,got=%u,x=%.3f,y=%.3f,z=%.3f,g=%.3f\n", tx, static_cast<unsigned>(got), x, y, z,
                  sqrtf(x * x + y * y + z * z));
    delay(100);
  }
  Wire.end();
  Serial.println("ACC DONE");
}

void ws2812(int pin) {
  const uint8_t colours[][3] = {{40, 0, 0}, {0, 40, 0}, {0, 0, 40}, {0, 0, 0}};
  for (const auto& c : colours) {
    rgbLedWrite(pin, c[0], c[1], c[2]);
    delay(700);
  }
  pinMode(pin, INPUT);
  Serial.printf("WS DONE,%d\n", pin);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  releaseAll();
}

void loop() {
  if (!Serial.available()) return;
  const String line = Serial.readStringUntil('\n');
  if (line.length() == 0) return;
  const char cmd = line[0];
  const int pin = line.substring(1).toInt();
  bool known = false;
  for (int p : kPins) known = known || p == pin;

  if (cmd == 's') scan();
  else if (cmd == 'i') i2cSearch();
  else if (cmd == 'b') watchButtons();
  else if (cmd == 'k') shortTest();
  else if (cmd == 'a') accel();
  else if (cmd == 'x') { releaseAll(); Serial.println("RELEASED"); }
  else if ((cmd == 'h' || cmd == 'l') && known) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, cmd == 'h' ? HIGH : LOW);
    Serial.printf("DRIVE,%d,%c\n", pin, cmd);
  } else if (cmd == 'w' && known) ws2812(pin);
  else Serial.println("?");
}
