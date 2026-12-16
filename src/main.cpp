#include <Arduino.h>
#include <TFT_eSPI.h>
#include "driver/twai.h"

TFT_eSPI tft = TFT_eSPI();
const int BL_PIN = 32;
const gpio_num_t HSCAN_TX_PIN = GPIO_NUM_21;
const gpio_num_t HSCAN_RX_PIN = GPIO_NUM_22;

unsigned long hsCount = 0;
uint32_t lastId = 0;
uint8_t lastData[8] = {0};

void setup() {
  pinMode(BL_PIN, OUTPUT);
  digitalWrite(BL_PIN, LOW);
  ledcSetup(0, 5000, 8);
  ledcAttachPin(BL_PIN, 0);
  ledcWrite(0, 255);

  tft.init();
  tft.setRotation(2);
  tft.fillScreen(0x0000);

  // Обов'язкова підтяжка TX (21) у HIGH та RX (22) у PULLUP перед запуском TWAI
  pinMode(HSCAN_TX_PIN, OUTPUT);
  digitalWrite(HSCAN_TX_PIN, HIGH);
  gpio_set_pull_mode(HSCAN_RX_PIN, GPIO_PULLUP_ONLY);

  twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(HSCAN_TX_PIN, HSCAN_RX_PIN, TWAI_MODE_NORMAL);
  twai_timing_config_t t_config = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

  twai_driver_install(&g_config, &t_config, &f_config);
  twai_start();
}

unsigned long lastDraw = 0;

void loop() {
  twai_message_t rxMsg;
  while (twai_receive(&rxMsg, 0) == ESP_OK) {
    hsCount++;
    lastId = rxMsg.identifier;
    memcpy(lastData, rxMsg.data, 8);
  }

  if (millis() - lastDraw >= 200) {
    lastDraw = millis();
    twai_status_info_t status;
    twai_get_status_info(&status);

    if (status.state == TWAI_STATE_BUS_OFF) {
      twai_initiate_recovery();
    } else if (status.state == TWAI_STATE_STOPPED) {
      twai_start();
    }

    tft.setTextFont(1);
    tft.setTextSize(1);
    tft.setTextColor(hsCount > 0 ? 0x07E0 : 0xD260, 0x0000);
    tft.setCursor(8, 16);
    tft.printf("HS-CAN PKT: %lu          ", hsCount);

    tft.setCursor(8, 36);
    tft.printf("ID %03lX: %02X %02X %02X %02X %02X %02X",
               lastId, lastData[0], lastData[1], lastData[2],
               lastData[3], lastData[4], lastData[5]);
  }
}
