#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <mcp_can.h>
#include "driver/twai.h"

TFT_eSPI tft = TFT_eSPI();

// Піни CAN-шини
#define HS_CAN_TX GPIO_NUM_21
#define HS_CAN_RX GPIO_NUM_22
const int MCP_CS_PIN = 5;
const int BL_PIN = 32;
MCP_CAN LS_CAN(MCP_CS_PIN);
bool lsCanReady = false;

#define COL_BG    0x0000
#define COL_AMBER 0xD260
#define COL_GREEN 0x07E0
#define COL_RED   0xF800

uint32_t hsCount = 0;
uint32_t lsCount = 0;

// Зберігаємо 8 різних ID з LS-CAN та їхні байти для аналізу
struct CanLog {
  uint32_t id;
  uint8_t len;
  uint8_t data[8];
};
CanLog lsLogs[8];
int lsLogCount = 0;

void recordLsPacket(uint32_t id, uint8_t len, uint8_t* buf) {
  for (int i = 0; i < lsLogCount; i++) {
    if (lsLogs[i].id == id) {
      lsLogs[i].len = len;
      memcpy(lsLogs[i].data, buf, 8);
      return;
    }
  }
  if (lsLogCount < 8) {
    lsLogs[lsLogCount].id = id;
    lsLogs[lsLogCount].len = len;
    memcpy(lsLogs[lsLogCount].data, buf, 8);
    lsLogCount++;
  }
}

void setup() {
  Serial.begin(115200);

  ledcSetup(0, 5000, 8);
  ledcAttachPin(BL_PIN, 0);
  ledcWrite(0, 255);

  tft.init();
  tft.setRotation(2);
  tft.fillScreen(COL_BG);

  // HS-CAN (500 kbps)
  twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(HS_CAN_TX, HS_CAN_RX, TWAI_MODE_NORMAL);
  twai_timing_config_t t_config = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  if (twai_driver_install(&g_config, &t_config, &f_config) == ESP_OK) {
    twai_start();
  }

  // LS-CAN (33.3 kbps)
  if (LS_CAN.begin(MCP_ANY, CAN_33K3BPS, MCP_8MHZ) == CAN_OK) {
    LS_CAN.setMode(MCP_NORMAL);
    lsCanReady = true;
  }
}

unsigned long lastScreen = 0;

void loop() {
  // Читання HS-CAN
  twai_message_t msg;
  while (twai_receive(&msg, 0) == ESP_OK) {
    hsCount++;
  }

  // Читання LS-CAN
  if (lsCanReady && LS_CAN.checkReceive() == CAN_MSGAVAIL) {
    long unsigned int rxId;
    unsigned char len = 0;
    unsigned char buf[8];
    LS_CAN.readMsgBuf(&rxId, &len, buf);
    lsCount++;
    recordLsPacket(rxId & 0x1FFFFFFF, len, buf);
  }

  // Вивід таблиці пакетів на екран раз на 500 мс
  if (millis() - lastScreen >= 500) {
    lastScreen = millis();
    tft.setTextFont(1);
    tft.setTextSize(1);
    tft.setTextColor(COL_GREEN, COL_BG);

    tft.setCursor(6, 8);
    tft.printf("HS RX: %lu   LS RX: %lu      ", hsCount, lsCount);
    tft.drawFastHLine(0, 22, 240, COL_AMBER);

    tft.setTextColor(COL_AMBER, COL_BG);
    for (int i = 0; i < lsLogCount; i++) {
      int y = 32 + i * 32;
      tft.setCursor(6, y);
      tft.printf("ID %03lX [%d]:", lsLogs[i].id, lsLogs[i].len);
      tft.setCursor(6, y + 12);
      tft.printf("%02X %02X %02X %02X %02X %02X %02X %02X",
                 lsLogs[i].data[0], lsLogs[i].data[1], lsLogs[i].data[2], lsLogs[i].data[3],
                 lsLogs[i].data[4], lsLogs[i].data[5], lsLogs[i].data[6], lsLogs[i].data[7]);
    }
  }
}
