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

void applyMovement(const cdtp::CommandFrame& frame) {
  if (frame.command != movement) {
    movement = frame.command;
    Serial.printf("movement=%s seq=%lu sender_ms=%lu\n", kCommands[movement],
                  static_cast<unsigned long>(frame.sequence),
                  static_cast<unsigned long>(frame.sender_ms));
  }
}

void expireLink(uint32_t now) {
  if (armed && now - lastReceiptMs >= cdtp::kLinkTimeoutMs) {
    armed = false;
    movement = kStop;
    Serial.println("movement=STOP reason=timeout");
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
    Serial.println("movement=STOP reason=neutral_received");
  } else if (!cdtp::isNewerSequence(packet.frame.sequence, lastSequence)) {
    return;
  }

  lastSequence = packet.frame.sequence;
  lastReceiptMs = packet.received_ms;
  applyMovement(packet.frame);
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
