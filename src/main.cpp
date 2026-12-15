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

struct PacketState {
  uint32_t id;
  uint8_t len;
  uint8_t data[8];
  uint8_t prev[8];
  unsigned long lastChange;
};

PacketState pkts[32];
int pktCount = 0;

void processPacket(uint32_t id, uint8_t len, uint8_t* buf) {
  // Ігноруємо пакети, що постійно шумлять (оберти, швидкість, таймери)
  if (id == 0x108 || id == 0x145 || id == 0x100 || id == 0x440) return;

  for (int i = 0; i < pktCount; i++) {
    if (pkts[i].id == id) {
      bool changed = false;
      for (int b = 0; b < len; b++) {
        if (pkts[i].data[b] != buf[b]) {
          changed = true;
          break;
        }
      }
      if (changed) {
        memcpy(pkts[i].prev, pkts[i].data, 8);
        memcpy(pkts[i].data, buf, 8);
        pkts[i].len = len;
        pkts[i].lastChange = millis();
      }
      return;
    }
  }
  if (pktCount < 32) {
    pkts[pktCount].id = id;
    pkts[pktCount].len = len;
    memcpy(pkts[pktCount].data, buf, 8);
    memcpy(pkts[pktCount].prev, buf, 8);
    pkts[pktCount].lastChange = 0;
    pktCount++;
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
    processPacket(rxId & 0x1FFFFFFF, len, buf);
  }

  if (millis() - lastDraw >= 300) {
    lastDraw = millis();
    tft.setTextFont(1);
    tft.setTextSize(1);
    tft.setTextColor(COL_GREEN, COL_BG);
    tft.setCursor(6, 6);
    tft.print("DETECTOR: Open Door / Turn Lights!");
    tft.drawFastHLine(0, 18, 240, COL_AMBER);

    int row = 0;
    for (int i = 0; i < pktCount && row < 8; i++) {
      // Виводимо пакети, які змінювалися за останні 12 секунд
      if (pkts[i].lastChange > 0 && (millis() - pkts[i].lastChange < 12000)) {
        int y = 26 + row * 35;
        tft.setTextColor(COL_RED, COL_BG);
        tft.setCursor(6, y);
        tft.printf("ID %03lX  (bylo -> stalo):        ", pkts[i].id);

        tft.setTextColor(COL_AMBER, COL_BG);
        tft.setCursor(6, y + 11);
        tft.printf("OLD: %02X %02X %02X %02X %02X %02X %02X %02X",
                   pkts[i].prev[0], pkts[i].prev[1], pkts[i].prev[2], pkts[i].prev[3],
                   pkts[i].prev[4], pkts[i].prev[5], pkts[i].prev[6], pkts[i].prev[7]);

        tft.setTextColor(COL_GREEN, COL_BG);
        tft.setCursor(6, y + 21);
        tft.printf("NEW: %02X %02X %02X %02X %02X %02X %02X %02X",
                   pkts[i].data[0], pkts[i].data[1], pkts[i].data[2], pkts[i].data[3],
                   pkts[i].data[4], pkts[i].data[5], pkts[i].data[6], pkts[i].data[7]);
        row++;
      }
    }
  }
}
