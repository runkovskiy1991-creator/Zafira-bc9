#include <Arduino.h>
#include <TFT_eSPI.h>
#include "driver/twai.h"

TFT_eSPI tft = TFT_eSPI();
const int BL_PIN = 32;
const gpio_num_t HSCAN_TX_PIN = GPIO_NUM_21;
const gpio_num_t HSCAN_RX_PIN = GPIO_NUM_22;

struct SpeedPreset {
  const char* name;
  twai_timing_config_t timing;
};

// Налаштування таймінгів для всіх шин Opel (HS-CAN 500k, 250k, 125k, 100k та MS-CAN 95.2k)
SpeedPreset presets[] = {
  { "500 kbps (HS-CAN)", TWAI_TIMING_CONFIG_500KBITS() },
  { "250 kbps",          TWAI_TIMING_CONFIG_250KBITS() },
  { "125 kbps",          TWAI_TIMING_CONFIG_125KBITS() },
  { "100 kbps",          TWAI_TIMING_CONFIG_100KBITS() },
  { "95.2 kbps (MS-CAN)", { .brp = 42, .tseg_1 = 15, .tseg_2 = 4, .sjw = 3, .triple_sampling = false } }
};

int curPreset = 0;
bool locked = false;
unsigned long pktCount = 0;
uint32_t lastId = 0;
uint8_t lastData[8] = {0};

void startCanWithPreset(int idx) {
  twai_stop();
  twai_driver_uninstall();
  delay(20);

  gpio_set_pull_mode(HSCAN_RX_PIN, GPIO_PULLUP_ONLY);
  twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(HSCAN_TX_PIN, HSCAN_RX_PIN, TWAI_MODE_LISTEN_ONLY);
  twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

  if (twai_driver_install(&g_config, &presets[idx].timing, &f_config) == ESP_OK) {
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

  startCanWithPreset(curPreset);
}

unsigned long lastSwitch = 0;
unsigned long lastDraw = 0;

void loop() {
  twai_message_t rxMsg;
  while (twai_receive(&rxMsg, 0) == ESP_OK) {
    pktCount++;
    locked = true; // Знайшли правильну швидкість!
    lastId = rxMsg.identifier;
    memcpy(lastData, rxMsg.data, 8);
  }

  // Якщо пакети ще не спіймали — кожні 1.5 сек пробуємо наступну швидкість
  if (!locked && (millis() - lastSwitch >= 1500)) {
    lastSwitch = millis();
    curPreset = (curPreset + 1) % 5;
    startCanWithPreset(curPreset);
  }

  if (millis() - lastDraw >= 200) {
    lastDraw = millis();
    twai_status_info_t status;
    twai_get_status_info(&status);

    tft.setTextFont(1);
    tft.setTextSize(1);
    tft.setCursor(6, 12);
    tft.setTextColor(locked ? 0x07E0 : 0xD260, 0x0000);
    tft.printf("SPEED: %s      ", presets[curPreset].name);

    tft.setCursor(6, 30);
    tft.printf("PKT: %lu | RX_ERR: %lu   ", pktCount, status.rx_error_counter);

    tft.setCursor(6, 50);
    tft.printf("ID %03lX: %02X %02X %02X %02X %02X",
               lastId, lastData[0], lastData[1], lastData[2], lastData[3], lastData[4]);
  }
}
