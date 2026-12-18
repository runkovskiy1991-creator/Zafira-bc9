#include <Arduino.h>
#include <TFT_eSPI.h>
#include "driver/twai.h"

TFT_eSPI tft = TFT_eSPI();

const int BL_PIN = 32;
const gpio_num_t TX_PIN = GPIO_NUM_21;
const gpio_num_t RX_PIN = GPIO_NUM_22;

volatile uint32_t pulseCount = 0;
void IRAM_ATTR onPulse() { pulseCount++; }

const char* baudNames[4] = { "500 kbps (HS)", "95.2 kbps (MS)", "125 kbps", "250 kbps" };

void setupTwai(int idx, twai_mode_t mode) {
  twai_stop();
  twai_driver_uninstall();

  twai_general_config_t g_cfg = TWAI_GENERAL_CONFIG_DEFAULT(TX_PIN, RX_PIN, mode);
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
  Serial.begin(115200);

  tft.init();
  tft.setRotation(2);
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_ORANGE, TFT_BLACK);
  tft.setTextSize(2);
  tft.drawString("CAN DIAGNOSTIC", 20, 10);
  tft.drawFastHLine(0, 35, 240, TFT_RED);

  attachInterrupt(digitalPinToInterrupt(RX_PIN), onPulse, FALLING);
}

void loop() {
  for (int b = 0; b < 4; b++) {
    pulseCount = 0;
    uint32_t okPackets = 0;
    uint32_t lastId = 0;
    setupTwai(b, TWAI_MODE_LISTEN_ONLY);

    unsigned long startMs = millis();
    while (millis() - startMs < 3500) {
      twai_message_t msg;
      while (twai_receive(&msg, 0) == ESP_OK) {
        okPackets++;
        lastId = msg.identifier;
      }

      twai_status_info_t st;
      twai_get_status_info(&st);

      tft.fillRect(0, 45, 240, 200, TFT_BLACK);
      tft.setTextColor(TFT_CYAN, TFT_BLACK);
      tft.drawString(baudNames[b], 10, 50);

      tft.setTextColor(TFT_WHITE, TFT_BLACK);
      tft.drawString("IMP (GPIO22): " + String(pulseCount), 10, 85);

      tft.setTextColor(okPackets > 0 ? TFT_GREEN : TFT_YELLOW, TFT_BLACK);
      tft.drawString("CAN OK: " + String(okPackets), 10, 115);

      if (okPackets > 0) {
        tft.drawString("LAST ID: 0x" + String(lastId, HEX), 10, 145);
      }

      tft.setTextColor(st.bus_error_count > 0 ? TFT_RED : TFT_DARKGREY, TFT_BLACK);
      tft.drawString("BUS ERR: " + String(st.bus_error_count), 10, 175);
      tft.drawString("STATE: " + String(st.state), 10, 205);

      delay(250);
    }
  }

  // Тест передачі TX (GPIO 21 -> SN65HVD230 -> GPIO 22)
  setupTwai(0, TWAI_MODE_NO_ACK);
  twai_message_t tx = {};
  tx.identifier = 0x7DF;
  tx.data_length_code = 8;
  tx.data[0] = 0x02; tx.data[1] = 0x01; tx.data[2] = 0x00;
  esp_err_t res = twai_transmit(&tx, pdMS_TO_TICKS(100));
  delay(50);
  twai_status_info_t stTx;
  twai_get_status_info(&stTx);

  tft.fillRect(0, 245, 240, 75, TFT_BLACK);
  tft.drawFastHLine(0, 245, 240, TFT_ORANGE);
  tft.setTextColor(res == ESP_OK && stTx.bus_error_count == 0 ? TFT_GREEN : TFT_RED, TFT_BLACK);
  tft.drawString("TX TEST: " + String(res == ESP_OK ? "SENT" : "FAIL"), 10, 255);
  tft.drawString("TX ERR: " + String(stTx.bus_error_count), 10, 285);
  delay(2000);
}
