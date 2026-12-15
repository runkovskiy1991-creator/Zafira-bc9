#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <mcp_can.h>

TFT_eSPI tft = TFT_eSPI();
const int MCP_CS_PIN = 5;
const int BL_PIN = 32;
MCP_CAN LS_CAN(MCP_CS_PIN);

#define COL_BG    0x0000
#define COL_AMBER 0xD260
#define COL_GREEN 0x07E0

struct CanLog {
  uint32_t id;
  uint8_t len;
  uint8_t data[8];
};
CanLog lsLogs[8];
int lsLogCount = 0;

void recordLsPacket(uint32_t id, uint8_t len, uint8_t* buf) {
  if (id <= 0x370) return; // Пропускаємо вже відомі пакети, ловимо 0x375..0x7FF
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
  ledcSetup(0, 5000, 8);
  ledcAttachPin(BL_PIN, 0);
  ledcWrite(0, 255);

  tft.init();
  tft.setRotation(2);
  tft.fillScreen(COL_BG);

  if (LS_CAN.begin(MCP_ANY, CAN_33K3BPS, MCP_8MHZ) == CAN_OK) {
    LS_CAN.setMode(MCP_NORMAL);
  }
}

unsigned long lastScreen = 0;

void loop() {
  if (LS_CAN.checkReceive() == CAN_MSGAVAIL) {
    long unsigned int rxId;
    unsigned char len = 0;
    unsigned char buf[8];
    LS_CAN.readMsgBuf(&rxId, &len, buf);
    recordLsPacket(rxId & 0x1FFFFFFF, len, buf);
  }

  if (millis() - lastScreen >= 500) {
    lastScreen = millis();
    tft.setTextFont(1);
    tft.setTextSize(1);
    tft.setTextColor(COL_GREEN, COL_BG);
    tft.setCursor(6, 8);
    tft.print("LS-CAN ID > 0x370 (ODO & BATT):");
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
