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
#define COL_RED   0xF800

uint8_t btn175[8] = {0};
uint8_t lastPressed175[8] = {0};
uint8_t eng108[8] = {0};
uint8_t eng110[8] = {0};
uint8_t eng130[8] = {0};
uint8_t eng145[8] = {0};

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

unsigned long lastDraw = 0;

void loop() {
  if (LS_CAN.checkReceive() == CAN_MSGAVAIL) {
    long unsigned int rxId;
    unsigned char len = 0;
    unsigned char buf[8];
    LS_CAN.readMsgBuf(&rxId, &len, buf);
    uint32_t id = rxId & 0x1FFFFFFF;

    if (id == 0x175) {
      memcpy(btn175, buf, 8);
      bool anyNonZero = false;
      for (int i = 0; i < len; i++) {
        if (buf[i] != 0x00) { anyNonZero = true; break; }
      }
      if (anyNonZero) memcpy(lastPressed175, buf, 8);
    } else if (id == 0x108) {
      memcpy(eng108, buf, 8);
    } else if (id == 0x110) {
      memcpy(eng110, buf, 8);
    } else if (id == 0x130) {
      memcpy(eng130, buf, 8);
    } else if (id == 0x145) {
      memcpy(eng145, buf, 8);
    }
  }

  if (millis() - lastDraw >= 200) {
    lastDraw = millis();
    tft.setTextFont(1);
    tft.setTextSize(1);

    tft.setTextColor(COL_RED, COL_BG);
    tft.setCursor(6, 8);
    tft.print("1. PRESS PHONE BUTTON ON STEERING:");

    tft.setTextColor(COL_GREEN, COL_BG);
    tft.setCursor(6, 22);
    tft.printf("LAST 175: %02X %02X %02X %02X %02X %02X %02X %02X",
               lastPressed175[0], lastPressed175[1], lastPressed175[2], lastPressed175[3],
               lastPressed175[4], lastPressed175[5], lastPressed175[6], lastPressed175[7]);

    tft.drawFastHLine(0, 38, 240, COL_AMBER);

    tft.setTextColor(COL_RED, COL_BG);
    tft.setCursor(6, 46);
    tft.print("2. START ENGINE & PRESS GAS PEDAL:");

    tft.setTextColor(COL_AMBER, COL_BG);
    tft.setCursor(6, 64);
    tft.printf("108: %02X %02X %02X %02X %02X %02X %02X %02X",
               eng108[0], eng108[1], eng108[2], eng108[3],
               eng108[4], eng108[5], eng108[6], eng108[7]);

    tft.setCursor(6, 84);
    tft.printf("110: %02X %02X %02X %02X %02X %02X %02X %02X",
               eng110[0], eng110[1], eng110[2], eng110[3],
               eng110[4], eng110[5], eng110[6], eng110[7]);

    tft.setCursor(6, 104);
    tft.printf("130: %02X %02X %02X %02X %02X %02X %02X %02X",
               eng130[0], eng130[1], eng130[2], eng130[3],
               eng130[4], eng130[5], eng130[6], eng130[7]);

    tft.setCursor(6, 124);
    tft.printf("145: %02X %02X %02X %02X %02X %02X %02X %02X",
               eng145[0], eng145[1], eng145[2], eng145[3],
               eng145[4], eng145[5], eng145[6], eng145[7]);
  }
}
