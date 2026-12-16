#include <Arduino.h>
#include <TFT_eSPI.h>
#include "driver/twai.h"

TFT_eSPI tft = TFT_eSPI();
const int BL_PIN = 32;

bool swapped = false;
bool locked = false;
unsigned long pktCount = 0;
uint32_t lastId = 0;
uint8_t lastData[8] = {0};

void setupTwaiPins(bool swapPins) {
  twai_stop();
  twai_driver_uninstall();
  delay(20);

  gpio_num_t txPin = swapPins ? GPIO_NUM_22 : GPIO_NUM_21;
  gpio_num_t rxPin = swapPins ? GPIO_NUM_21 : GPIO_NUM_22;

  gpio_set_pull_mode(rxPin, GPIO_PULLUP_ONLY);

  twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(txPin, rxPin, TWAI_MODE_LISTEN_ONLY);
  twai_timing_config_t t_config = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

  if (twai_driver_install(&g_config, &t_config, &f_config) == ESP_OK) {
    twai_start();
  }
}

void setup() {
  pinMode(BL_PIN, OUTPUT);
  digitalWrite(BL_PIN, LOW);
  ledcSetup(0, 5000, 8);
  ledcAttachPin(BL_PIN, 0);
  ledcWrite(0, 255);

  tft.init();
  tft.setRotation(2);
  tft.fillScreen(0x0000);

  setupTwaiPins(false);
}

unsigned long lastSwitch = 0;
unsigned long lastDraw = 0;

void loop() {
  twai_message_t rxMsg;
  while (twai_receive(&rxMsg, 0) == ESP_OK) {
    pktCount++;
    locked = true;
    lastId = rxMsg.identifier;
    memcpy(lastData, rxMsg.data, 8);
  }

  // Кожні 2 секунди міняємо піни 21 і 22 місцями, доки не підуть пакети
  if (!locked && (millis() - lastSwitch >= 2000)) {
    lastSwitch = millis();
    swapped = !swapped;
    setupTwaiPins(swapped);
  }

  if (millis() - lastDraw >= 200) {
    lastDraw = millis();
    twai_status_info_t status;
    twai_get_status_info(&status);

    tft.setTextFont(1);
    tft.setTextSize(1);

    tft.setCursor(6, 12);
    tft.setTextColor(locked ? 0x07E0 : 0xD260, 0x0000);
    tft.printf("PINS: %s      ", swapped ? "TX=22, RX=21 (SWAPPED)" : "TX=21, RX=22 (NORMAL) ");

    tft.setCursor(6, 30);
    tft.printf("PKT: %lu | RX_ERR: %lu   ", pktCount, status.rx_error_counter);

    tft.setCursor(6, 50);
    tft.printf("ID %03lX: %02X %02X %02X %02X %02X",
               lastId, lastData[0], lastData[1], lastData[2], lastData[3], lastData[4]);
  }
}
