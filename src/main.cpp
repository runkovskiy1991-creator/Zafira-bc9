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

struct CanItem {
  uint32_t id;
  uint8_t len;
  uint8_t data[8];
};

CanItem basePkts[48];
int baseCount = 0;

uint32_t caughtId = 0;
uint8_t caughtLen = 0;
uint8_t caughtOld[8] = {0};
uint8_t caughtNew[8] = {0};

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

unsigned long startTime = 0;
unsigned long lastDraw = 0;

void loop() {
  if (startTime == 0) startTime = millis();

  if (LS_CAN.checkReceive() == CAN_MSGAVAIL) {
    long unsigned int rxId;
    unsigned char len = 0;
    unsigned char buf[8];
    LS_CAN.readMsgBuf(&rxId, &len, buf);
    uint32_t id = rxId & 0x1FFFFFFF;

    // Ігноруємо фонові лічильники швидкості/обертів
    if (id == 0x108 || id == 0x145 || id == 0x100 || id == 0x440 || id == 0x500) return;

    bool found = false;
    for (int i = 0; i < baseCount; i++) {
      if (basePkts[i].id == id) {
        found = true;
        // Після 2 секунд прогріву ловимо перше натискання кнопки на кермі!
        if (millis() - startTime > 2000) {
          for (int b = 0; b < len; b++) {
            if (basePkts[i].data[b] != buf[b]) {
              caughtId = id;
              caughtLen = len;
              memcpy(caughtOld, basePkts[i].data, 8);
              memcpy(caughtNew, buf, 8);
              break;
            }
          }
        }
        memcpy(basePkts[i].data, buf, 8);
        break;
      }
    }
    if (!found && baseCount < 48) {
      basePkts[baseCount].id = id;
      basePkts[baseCount].len = len;
      memcpy(basePkts[baseCount].data, buf, 8);
      baseCount++;
    }
  }

  if (millis() - lastDraw >= 250) {
    lastDraw = millis();
    tft.setTextFont(1);
    tft.setTextSize(1);

    tft.setTextColor(COL_RED, COL_BG);
    tft.setCursor(6, 10);
    tft.print("1. Wait 2 sec, then PRESS PHONE BTN!");
    tft.drawFastHLine(0, 24, 240, COL_AMBER);

    if (caughtId > 0) {
      tft.setTextColor(COL_GREEN, COL_BG);
      tft.setCursor(6, 36);
      tft.printf("CAUGHT BUTTON ID: 0x%03lX [%d]     ", caughtId, caughtLen);

      tft.setTextColor(COL_AMBER, COL_BG);
      tft.setCursor(6, 52);
      tft.printf("OLD: %02X %02X %02X %02X %02X %02X %02X %02X",
                 caughtOld[0], caughtOld[1], caughtOld[2], caughtOld[3],
                 caughtOld[4], caughtOld[5], caughtOld[6], caughtOld[7]);

      tft.setTextColor(COL_GREEN, COL_BG);
      tft.setCursor(6, 66);
      tft.printf("NEW: %02X %02X %02X %02X %02X %02X %02X %02X",
                 caughtNew[0], caughtNew[1], caughtNew[2], caughtNew[3],
                 caughtNew[4], caughtNew[5], caughtNew[6], caughtNew[7]);
    } else {
      tft.setTextColor(COL_AMBER, COL_BG);
      tft.setCursor(6, 40);
      tft.print("Listening ALL CAN IDs...          ");
    }
  }
}
