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
bool has170 = false, has295 = false, has305 = false;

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
    long unsigned int rxId;
    unsigned char len = 0;
    unsigned char buf[8];
    LS_CAN.readMsgBuf(&rxId, &len, buf);
    uint32_t id = rxId & 0x1FFFFFFF;

    if (id == 0x170) { memcpy(p170, buf, 8); has170 = true; }
    else if (id == 0x295) { memcpy(p295, buf, 8); has295 = true; }
    else if (id == 0x305) { memcpy(p305, buf, 8); has305 = true; }
  }

  if (millis() - lastDraw >= 200) {
    lastDraw = millis();
    tft.setTextFont(1);
    tft.setTextSize(1);

    tft.setTextColor(0x07E0, 0x0000);
    tft.setCursor(6, 10);
    tft.print("TEST 1: KEY OFF -> KEY ON (IGNITION)");
    tft.setCursor(6, 22);
    tft.print("TEST 2: TURN DIMMER WHEEL (LIGHTS ON)");
    tft.drawFastHLine(0, 36, 240, 0xD260);

    tft.setTextColor(0xD260, 0x0000);
    tft.setCursor(6, 48);
    tft.printf("170: %02X %02X %02X %02X %02X %02X %02X %02X %s",
               p170[0], p170[1], p170[2], p170[3], p170[4], p170[5], p170[6], p170[7], has170 ? "" : "(no)");

    tft.setCursor(6, 72);
    tft.printf("295: %02X %02X %02X %02X %02X %02X %02X %02X %s",
               p295[0], p295[1], p295[2], p295[3], p295[4], p295[5], p295[6], p295[7], has295 ? "" : "(no)");

    tft.setCursor(6, 96);
    tft.printf("305: %02X %02X %02X %02X %02X %02X %02X %02X %s",
               p305[0], p305[1], p305[2], p305[3], p305[4], p305[5], p305[6], p305[7], has305 ? "" : "(no)");
  }
}
