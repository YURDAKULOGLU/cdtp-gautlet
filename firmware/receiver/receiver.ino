#include <Arduino.h>
#include <WiFi.h>
#include <esp_arduino_version.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <string.h>

#include <protocol.h>
#include "config.h"

namespace {

// Build with -DCDTP_PANEL=1 to feed the PC simulator from this board over USB:
// each accepted frame becomes a CDTP2 line and the readable log lines are off,
// because the simulator treats any other line as an invalid frame. Pitch and
// roll are not in the radio packet, so they are sent as 0.
#ifndef CDTP_PANEL
#define CDTP_PANEL 0
#endif
constexpr bool kPanel = CDTP_PANEL != 0;

static_assert(config::kChannel >= 1 && config::kChannel <= 13, "Set a valid Wi-Fi channel");

constexpr uint8_t kStop = 0;
constexpr unsigned kQueueCapacity = 8;
constexpr const char* kCommands[] = {"STOP", "FORWARD", "BACKWARD", "LEFT", "RIGHT"};

struct ReceivedFrame {
  cdtp::CommandFrame frame;
  uint32_t received_ms;
};

QueueHandle_t inbox = nullptr;
bool armed = false;
uint32_t lastSequence = 0;
uint32_t lastReceiptMs = 0;
uint8_t movement = kStop;
// Drive in -100..100. The robot integration reads these as its motion reference.
int8_t speed = 0;
int8_t turn = 0;
constexpr int kReportStep = 10;  // Print when speed or turn moves this much.

void enqueueFrame(const uint8_t* source, const uint8_t* data, int length) {
  if (!source || memcmp(source, config::kPeerMac, sizeof(config::kPeerMac)) != 0) {
    return;
  }

  ReceivedFrame packet;
  if (cdtp::decodeFrame(data, length, packet.frame)) {
    packet.received_ms = millis();
    xQueueSend(inbox, &packet, 0);
  }
}

#if ESP_ARDUINO_VERSION_MAJOR >= 3
void onReceive(const esp_now_recv_info_t* info, const uint8_t* data, int length) {
  if (info) {
    enqueueFrame(info->src_addr, data, length);
  }
}
#else
void onReceive(const uint8_t* source, const uint8_t* data, int length) {
  enqueueFrame(source, data, length);
}
#endif

void applyMovement(const cdtp::CommandFrame& frame, uint32_t received_ms) {
  const bool changed = frame.command != movement || abs(frame.speed - speed) >= kReportStep ||
                       abs(frame.turn - turn) >= kReportStep ||
                       ((frame.speed == 0) != (speed == 0)) || ((frame.turn == 0) != (turn == 0));
  movement = frame.command;
  speed = frame.speed;
  turn = frame.turn;
  if (kPanel) {
    Serial.printf("CDTP2,%lu,2,0.00,0.00,%u,%d,%d\n", static_cast<unsigned long>(frame.sequence),
                  static_cast<unsigned>(movement), speed, turn);
  } else if (changed) {
    Serial.printf("movement=%s speed=%d turn=%d seq=%lu sender_ms=%lu rx_ms=%lu\n",
                  kCommands[movement], speed, turn, static_cast<unsigned long>(frame.sequence),
                  static_cast<unsigned long>(frame.sender_ms), static_cast<unsigned long>(received_ms));
  }
}

void expireLink(uint32_t now) {
  if (armed && now - lastReceiptMs >= cdtp::kLinkTimeoutMs) {
    armed = false;
    movement = kStop;
    speed = 0;
    turn = 0;
    if (!kPanel) Serial.printf("movement=STOP speed=0 turn=0 reason=timeout rx_ms=%lu\n", static_cast<unsigned long>(now));
  }
}

void processFrame(const ReceivedFrame& packet) {
  const uint32_t now = millis();
  if (now - packet.received_ms >= cdtp::kLinkTimeoutMs) {
    return;
  }

  expireLink(packet.received_ms);
  if (!armed) {
    if (packet.frame.command != kStop) {
      return;
    }
    armed = true;
    if (!kPanel) Serial.println("movement=STOP reason=neutral_received");
  } else if (!cdtp::isNewerSequence(packet.frame.sequence, lastSequence)) {
    return;
  }

  lastSequence = packet.frame.sequence;
  lastReceiptMs = packet.received_ms;
  applyMovement(packet.frame, packet.received_ms);
}

void initializeRadio() {
  if (!WiFi.mode(WIFI_STA)) {
    Serial.println("Could not start Wi-Fi station.");
    return;
  }

  Serial.print("Receiver STA MAC: ");
  Serial.println(WiFi.macAddress());
  const uint8_t unsetMac[6] = {};
  if (memcmp(config::kPeerMac, unsetMac, sizeof(unsetMac)) == 0 ||
      (config::kPeerMac[0] & 1) != 0) {
    Serial.println("Set the transmitter STA MAC in config.h.");
    return;
  }

  WiFi.setTxPower(WIFI_POWER_8_5dBm);  // Same SuperMini limit as the transmitter; this side sends the acks.
  inbox = xQueueCreate(kQueueCapacity, sizeof(ReceivedFrame));
  if (!inbox ||
      esp_wifi_set_channel(config::kChannel, WIFI_SECOND_CHAN_NONE) != ESP_OK ||
      esp_now_init() != ESP_OK || esp_now_register_recv_cb(onReceive) != ESP_OK) {
    Serial.println("Could not start ESP-NOW.");
    return;
  }
  Serial.println("Waiting for STOP from the transmitter.");
}

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.println("movement=STOP reason=startup");
  initializeRadio();
}

void loop() {
  if (inbox) {
    ReceivedFrame packet;
    for (unsigned i = 0; i < kQueueCapacity && xQueueReceive(inbox, &packet, 0) == pdTRUE; ++i) {
      processFrame(packet);
    }
  }
  expireLink(millis());
  delay(1);
}
