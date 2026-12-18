#include <Arduino.h>
#include <TFT_eSPI.h>
#include "driver/twai.h"

TFT_eSPI tft = TFT_eSPI();

const int BL_PIN = 32;
const gpio_num_t TX_PIN = GPIO_NUM_21;
const gpio_num_t RX_PIN = GPIO_NUM_22;

const char* baudNames[4] = { "500 kbps (HS)", "95.2 kbps (MS)", "125 kbps", "250 kbps" };

void setupTwai(int idx) {
  twai_stop();
  twai_driver_uninstall();

  twai_general_config_t g_cfg = TWAI_GENERAL_CONFIG_DEFAULT(TX_PIN, RX_PIN, TWAI_MODE_LISTEN_ONLY);
  twai_timing_config_t t_cfg;
  if (idx == 0) t_cfg = TWAI_TIMING_CONFIG_500KBITS();
  else if (idx == 1) t_cfg = { .brp = 42, .tseg_1 = 15, .tseg_2 = 4, .sjw = 3, .triple_sampling = false };
  else if (idx == 2) t_cfg = TWAI_TIMING_CONFIG_125KBITS();
  else t_cfg = TWAI_TIMING_CONFIG_250KBITS();

  twai_filter_config_t f_cfg = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  twai_driver_install(&g_cfg, &t_cfg, &f_cfg);
  twai_start();
}

void setup() {
  pinMode(BL_PIN, OUTPUT);
  digitalWrite(BL_PIN, HIGH);

  tft.init();
  tft.setRotation(2);
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_ORANGE, TFT_BLACK);
  tft.setTextSize(2);
  tft.drawString("CAN PURE TEST", 25, 10);
  tft.drawFastHLine(0, 35, 240, TFT_RED);
}

void loop() {
  for (int b = 0; b < 4; b++) {
    uint32_t okPackets = 0;
    uint32_t lastId = 0;
    uint8_t lastData[8] = {0};
    uint8_t lastLen = 0;
    setupTwai(b);

    unsigned long startMs = millis();
    while (millis() - startMs < 3500) {
      twai_message_t msg;
      while (twai_receive(&msg, 0) == ESP_OK) {
        okPackets++;
        lastId = msg.identifier;
        lastLen = msg.data_length_code;
        for (int i = 0; i < lastLen && i < 8; i++) lastData[i] = msg.data[i];
      }

      twai_status_info_t st;
      twai_get_status_info(&st);

      tft.fillRect(0, 45, 240, 270, TFT_BLACK);
      tft.setTextColor(TFT_CYAN, TFT_BLACK);
      tft.drawString(baudNames[b], 10, 55);

      tft.setTextColor(okPackets > 0 ? TFT_GREEN : TFT_YELLOW, TFT_BLACK);
      tft.drawString("CAN OK: " + String(okPackets), 10, 95);

      if (okPackets > 0) {
        tft.setTextColor(TFT_GREEN, TFT_BLACK);
        tft.drawString("ID: 0x" + String(lastId, HEX), 10, 130);
        String hexStr = "";
        for (int i = 0; i < lastLen && i < 6; i++) {
          if (lastData[i] < 0x10) hexStr += "0";
          hexStr += String(lastData[i], HEX) + " ";
        }
        hexStr.toUpperCase();
        tft.drawString(hexStr, 10, 165);
      }

      tft.setTextColor(st.bus_error_count > 0 ? TFT_RED : TFT_DARKGREY, TFT_BLACK);
      tft.drawString("BUS ERR: " + String(st.bus_error_count), 10, 205);

      delay(250);
    }
  }
}
