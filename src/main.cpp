#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <mcp_can.h>

TFT_eSPI tft = TFT_eSPI();
const int MCP_CS_PIN = 5;
const int BL_PIN = 32;
MCP_CAN LS_CAN(MCP_CS_PIN);

uint8_t p170[8] = {0};
uint8_t p295[8] = {0};
uint8_t p305[8] = {0};
uint8_t minDim = 255, maxDim = 0;
unsigned long lastPktMs = 0;

void setup() {
  pinMode(BL_PIN, OUTPUT);
  digitalWrite(BL_PIN, LOW);
  ledcSetup(0, 5000, 8);
  ledcAttachPin(BL_PIN, 0);
  ledcWrite(0, 255);

  tft.init();
  tft.setRotation(2);
  tft.fillScreen(0x0000);

  if (LS_CAN.begin(MCP_ANY, CAN_33K3BPS, MCP_8MHZ) == CAN_OK) {
    LS_CAN.setMode(MCP_NORMAL);
  }
}

unsigned long lastDraw = 0;

void loop() {
  if (LS_CAN.checkReceive() == CAN_MSGAVAIL) {
    lastPktMs = millis();
    long unsigned int rxId;
    unsigned char len = 0;
    unsigned char buf[8];
    LS_CAN.readMsgBuf(&rxId, &len, buf);
    uint32_t id = rxId & 0x1FFFFFFF;

    if (id == 0x170) memcpy(p170, buf, 8);
    else if (id == 0x295) {
      memcpy(p295, buf, 8);
      if (buf[3] < minDim) minDim = buf[3];
      if (buf[3] > maxDim) maxDim = buf[3];
    }
    else if (id == 0x305) memcpy(p305, buf, 8);
  }

  if (millis() - lastDraw >= 200) {
    lastDraw = millis();
    unsigned long silentSec = (millis() - lastPktMs) / 1000;

    tft.setTextFont(1);
    tft.setTextSize(1);

    tft.setTextColor(0x07E0, 0x0000);
    tft.setCursor(6, 10);
    tft.printf("SILENT TIME: %lu sec       ", silentSec);

    tft.setCursor(6, 28);
    tft.setTextColor(0xD260, 0x0000);
    tft.printf("DIMMER NOW: %d (MIN:%d MAX:%d)   ", p295[3], minDim, maxDim);

    tft.drawFastHLine(0, 44, 240, 0xD260);

    tft.setCursor(6, 56);
    tft.printf("170: %02X %02X %02X %02X %02X %02X %02X",
               p170[0], p170[1], p170[2], p170[3], p170[4], p170[5], p170[6]);

    tft.setCursor(6, 80);
    tft.printf("295: %02X %02X %02X %02X %02X %02X %02X",
               p295[0], p295[1], p295[2], p295[3], p295[4], p295[5], p295[6]);

    tft.setCursor(6, 104);
    tft.printf("305: %02X %02X %02X %02X %02X %02X %02X",
               p305[0], p305[1], p305[2], p305[3], p305[4], p305[5], p305[6]);
  }
}
