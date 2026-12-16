#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <mcp_can.h>
#include "driver/twai.h"

TFT_eSPI tft = TFT_eSPI();

const int MCP_CS_PIN = 5;
const int BL_PIN = 32;
const gpio_num_t HSCAN_TX_PIN = GPIO_NUM_21;
const gpio_num_t HSCAN_RX_PIN = GPIO_NUM_22;

MCP_CAN LS_CAN(MCP_CS_PIN);
bool lsReady = false;
bool hsReady = false;

unsigned long lsCount = 0;
unsigned long hsCount = 0;

struct PktLog {
  uint32_t id;
  uint8_t len;
  uint8_t data[8];
};

PktLog lsLogs[6];
int lsLogNum = 0;

PktLog hsLogs[6];
int hsLogNum = 0;

#define COL_BG    0x0000
#define COL_GREEN 0x07E0
#define COL_RED   0xF800
#define COL_AMBER 0xD260

void saveLog(PktLog* arr, int& num, uint32_t id, uint8_t len, uint8_t* buf) {
  for (int i = 0; i < num; i++) {
    if (arr[i].id == id) {
      arr[i].len = len;
      memcpy(arr[i].data, buf, 8);
      return;
    }
  }
  if (num < 6) {
    arr[num].id = id;
    arr[num].len = len;
    memcpy(arr[num].data, buf, 8);
    num++;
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
  tft.fillScreen(COL_BG);

  // 1. Ініціалізація LS-CAN (MCP2515)
  if (LS_CAN.begin(MCP_ANY, CAN_33K3BPS, MCP_8MHZ) == CAN_OK) {
    LS_CAN.setMode(MCP_NORMAL);
    lsReady = true;
  }

  // 2. Ініціалізація HS-CAN (ESP32 TWAI на пінах 21/22)
  twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(HSCAN_TX_PIN, HSCAN_RX_PIN, TWAI_MODE_LISTEN_ONLY);
  twai_timing_config_t t_config = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

  if (twai_driver_install(&g_config, &t_config, &f_config) == ESP_OK) {
    if (twai_start() == ESP_OK) {
      hsReady = true;
    }
  }
}

unsigned long lastDraw = 0;

void loop() {
  // Читання LS-CAN
  if (lsReady && LS_CAN.checkReceive() == CAN_MSGAVAIL) {
    long unsigned int rxId;
    unsigned char len = 0;
    unsigned char buf[8];
    LS_CAN.readMsgBuf(&rxId, &len, buf);
    lsCount++;
    saveLog(lsLogs, lsLogNum, rxId & 0x1FFFFFFF, len, buf);
  }

  // Читання HS-CAN
  if (hsReady) {
    twai_message_t rxMsg;
    while (twai_receive(&rxMsg, 0) == ESP_OK) {
      hsCount++;
      saveLog(hsLogs, hsLogNum, rxMsg.identifier, rxMsg.data_length_code, rxMsg.data);
    }
  }

  if (millis() - lastDraw >= 250) {
    lastDraw = millis();
    tft.setTextFont(1);
    tft.setTextSize(1);

    // Статус LS-CAN
    tft.setCursor(4, 6);
    tft.setTextColor(lsReady ? COL_GREEN : COL_RED, COL_BG);
    tft.printf("LS-CAN (33k): %s", lsReady ? "INIT OK  " : "INIT FAIL");

    tft.setCursor(4, 18);
    tft.setTextColor(lsCount > 0 ? COL_GREEN : COL_AMBER, COL_BG);
    tft.printf("PKT: %lu          ", lsCount);

    for (int i = 0; i < lsLogNum; i++) {
      int y = 34 + i * 20;
      tft.setCursor(4, y);
      tft.setTextColor(COL_AMBER, COL_BG);
      tft.printf("%03lX: %02X %02X %02X %02X %02X",
                 lsLogs[i].id, lsLogs[i].data[0], lsLogs[i].data[1],
                 lsLogs[i].data[2], lsLogs[i].data[3], lsLogs[i].data[4]);
    }

    tft.drawFastHLine(0, 158, 240, COL_AMBER);

    // Статус HS-CAN
    tft.setCursor(4, 166);
    tft.setTextColor(hsReady ? COL_GREEN : COL_RED, COL_BG);
    tft.printf("HS-CAN (500k): %s", hsReady ? "INIT OK  " : "INIT FAIL");

    tft.setCursor(4, 178);
    tft.setTextColor(hsCount > 0 ? COL_GREEN : COL_AMBER, COL_BG);
    tft.printf("PKT: %lu          ", hsCount);

    for (int i = 0; i < hsLogNum; i++) {
      int y = 194 + i * 20;
      tft.setCursor(4, y);
      tft.setTextColor(COL_AMBER, COL_BG);
      tft.printf("%03lX: %02X %02X %02X %02X %02X",
                 hsLogs[i].id, hsLogs[i].data[0], hsLogs[i].data[1],
                 hsLogs[i].data[2], hsLogs[i].data[3], hsLogs[i].data[4]);
    }
  }
}
