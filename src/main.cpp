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

struct CanRow {
  uint32_t id;
  uint8_t len;
  uint8_t data[8];
};

CanRow fuelLogs[7];
int fuelLogCount = 0;

uint32_t lastBtnId = 0;
uint8_t lastBtnData[8] = {0};
unsigned long lastBtnTime = 0;

void recordFuelPacket(uint32_t id, uint8_t len, uint8_t* buf) {
  // Ловимо пакети, де передаються паливо, витрата та дані для дисплея
  if (!(id == 0x170 || id == 0x175 || id == 0x350 || id == 0x370 || id == 0x375 || id == 0x450 || id == 0x580)) return;

  for (int i = 0; i < fuelLogCount; i++) {
    if (fuelLogs[i].id == id) {
      fuelLogs[i].len = len;
      memcpy(fuelLogs[i].data, buf, 8);
      return;
    }
  }
  if (fuelLogCount < 7) {
    fuelLogs[fuelLogCount].id = id;
    fuelLogs[fuelLogCount].len = len;
    memcpy(fuelLogs[fuelLogCount].data, buf, 8);
    fuelLogCount++;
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

unsigned long lastDraw = 0;

void loop() {
  if (LS_CAN.checkReceive() == CAN_MSGAVAIL) {
    long unsigned int rxId;
    unsigned char len = 0;
    unsigned char buf[8];
    LS_CAN.readMsgBuf(&rxId, &len, buf);
    uint32_t id = rxId & 0x1FFFFFFF;

    // Кнопки керма в Opel LS-CAN (0x206, 0x205, 0x290)
    if (id == 0x206 || id == 0x205 || id == 0x290) {
      lastBtnId = id;
      memcpy(lastBtnData, buf, 8);
      lastBtnTime = millis();
    } else {
      recordFuelPacket(id, len, buf);
    }
  }

  if (millis() - lastDraw >= 300) {
    lastDraw = millis();
    tft.setTextFont(1);
    tft.setTextSize(1);

    // Верхній рядок: остання натиснута кнопка на кермі
    tft.setTextColor(COL_RED, COL_BG);
    tft.setCursor(6, 6);
    tft.print("PRESS PHONE BTN ON STEERING:");

    tft.setTextColor(COL_GREEN, COL_BG);
    tft.setCursor(6, 18);
    if (lastBtnId > 0) {
      tft.printf("ID %03lX: %02X %02X %02X %02X %02X %02X      ",
                 lastBtnId, lastBtnData[0], lastBtnData[1], lastBtnData[2],
                 lastBtnData[3], lastBtnData[4], lastBtnData[5]);
    } else {
      tft.print("Waiting for steering button...  ");
    }

    tft.drawFastHLine(0, 30, 240, COL_AMBER);

    // Нижня таблиця: паливні пакети
    tft.setTextColor(COL_AMBER, COL_BG);
    for (int i = 0; i < fuelLogCount; i++) {
      int y = 38 + i * 38;
      tft.setCursor(6, y);
      tft.printf("ID %03lX [%d]:", fuelLogs[i].id, fuelLogs[i].len);
      tft.setCursor(6, y + 13);
      tft.printf("%02X %02X %02X %02X %02X %02X %02X %02X",
                 fuelLogs[i].data[0], fuelLogs[i].data[1], fuelLogs[i].data[2], fuelLogs[i].data[3],
                 fuelLogs[i].data[4], fuelLogs[i].data[5], fuelLogs[i].data[6], fuelLogs[i].data[7]);
    }
  }
}
