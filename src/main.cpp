#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <mcp_can.h>
#include "driver/twai.h"

TFT_eSPI tft = TFT_eSPI();
TFT_eSprite numSpr = TFT_eSprite(&tft);

// Піни CAN-шини та підсвітки
#define HS_CAN_TX GPIO_NUM_21
#define HS_CAN_RX GPIO_NUM_22
const int MCP_CS_PIN = 5;
const int BL_PIN = 32;
MCP_CAN LS_CAN(MCP_CS_PIN);
bool lsCanReady = false;

// Кольори (темний насичений помаранчевий та червоний)
#define COL_BG         0x0000
#define COL_AMBER_DAY  0xD260 // Глибокий темно-помаранчевий (день)
#define COL_AMBER_NITE 0x7920 // Приглушений темно-помаранчевий (габарити)
#define COL_RED        0xF800 // Червоний для ліній та алармів

// Поточні показники
int coolantTemp = 93;
float batteryVolt = 13.8;
int vehicleSpeed = 128;
long totalOdo = 426876;
float tripOdo = 37.2;

// Статус освітлення
bool lightsOn = false;
bool prevLightsOn = false;
uint16_t activeAmber = COL_AMBER_DAY;

// Попередні показники
int prevCoolant = -999;
int prevVoltX10 = -999;
int prevSpeed   = -999;
long prevTripX10 = -999;
long prevOdo    = -999;

unsigned long lastDraw = 0;
unsigned long lastTripCalc = 0;

void drawThermometerIcon(int x, int y, uint16_t col) {
  tft.drawRoundRect(x + 4, y, 6, 17, 3, col);
  tft.fillCircle(x + 7, y + 18, 5, col);
  tft.fillRect(x + 5, y + 6, 4, 12, col);
  tft.drawFastHLine(x + 12, y + 3, 4, col);
  tft.drawFastHLine(x + 12, y + 8, 4, col);
  tft.drawFastHLine(x + 12, y + 13, 4, col);
}

void drawBatteryIcon(int x, int y, uint16_t col) {
  tft.drawRoundRect(x, y + 4, 24, 15, 2, col);
  tft.fillRect(x + 4, y, 5, 4, col);
  tft.fillRect(x + 15, y, 5, 4, col);
  tft.drawFastHLine(x + 14, y + 11, 6, col);
  tft.drawFastVLine(x + 17, y + 8, 6, col);
  tft.drawFastHLine(x + 4, y + 11, 5, col);
}

void readHSCAN() {
  twai_message_t msg;
  while (twai_receive(&msg, 0) == ESP_OK) {
    if (msg.identifier == 0x108) {
      vehicleSpeed = ((msg.data[4] << 8) | msg.data[5]) / 128;
    } else if (msg.identifier == 0x145) {
      coolantTemp = msg.data[1] - 40;
    }
  }
}

void readLSCAN() {
  if (!lsCanReady) return;
  long unsigned int rxId;
  unsigned char len = 0;
  unsigned char buf[8];

  while (LS_CAN.checkReceive() == CAN_MSGAVAIL) {
    LS_CAN.readMsgBuf(&rxId, &len, buf);
    if (rxId == 0x175) {
      batteryVolt = buf[1] / 10.0;
    } else if (rxId == 0x230) {
      lightsOn = ((buf[1] & 0x07) != 0);
    } else if (rxId == 0x510) {
      totalOdo = ((long)buf[1] << 16) | ((long)buf[2] << 8) | buf[3];
    }
  }
}

void drawStaticLayout() {
  tft.fillScreen(COL_BG);

  // Товсті червоні (6 px) закруглені лінії-розділювачі зверху та знизу
  tft.fillRoundRect(12, 45, 216, 6, 3, COL_RED);
  tft.fillRoundRect(12, 223, 216, 6, 3, COL_RED);

  tft.setTextDatum(MC_DATUM);
  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setTextColor(activeAmber, COL_BG);
  tft.drawString("km/h", 120, 196);
  tft.setTextDatum(TL_DATUM);
}

void drawSmoothField(int x, int y, int w, int h, const char* text, uint16_t color, uint8_t datum, bool useFont8) {
  numSpr.createSprite(w, h);
  numSpr.fillSprite(COL_BG);
  numSpr.setTextColor(color, COL_BG);
  numSpr.setTextDatum(datum);

  if (useFont8) {
    numSpr.setTextFont(8);
  } else {
    numSpr.setFreeFont(&FreeSansBold18pt7b);
  }

  int tx = (datum == MC_DATUM) ? (w / 2) : 0;
  int ty = h / 2;
  numSpr.drawString(text, tx, ty);
  numSpr.pushSprite(x, y);
  numSpr.deleteSprite();
}

void updateValues(bool forceRedraw) {
  char buf[16];

  if (forceRedraw || coolantTemp != prevCoolant) {
    prevCoolant = coolantTemp;
    uint16_t tempCol = (coolantTemp >= 112) ? COL_RED : activeAmber;
    drawThermometerIcon(12, 12, tempCol);
    sprintf(buf, "%d", coolantTemp);
    drawSmoothField(34, 8, 66, 32, buf, tempCol, ML_DATUM, false);
  }

  int voltX10 = (int)(batteryVolt * 10.0 + 0.5);
  if (forceRedraw || voltX10 != prevVoltX10) {
    prevVoltX10 = voltX10;
    uint16_t voltCol = (batteryVolt > 5.0 && (batteryVolt < 12.2 || batteryVolt > 15.2)) ? COL_RED : activeAmber;
    sprintf(buf, "%.1f", batteryVolt);
    drawSmoothField(118, 8, 78, 32, buf, voltCol, ML_DATUM, false);
    drawBatteryIcon(202, 13, voltCol);
  }

  if (forceRedraw || vehicleSpeed != prevSpeed) {
    prevSpeed = vehicleSpeed;
    sprintf(buf, "%d", vehicleSpeed);
    drawSmoothField(20, 88, 200, 84, buf, activeAmber, MC_DATUM, true);
  }

  long tripX10 = (long)(tripOdo * 10.0 + 0.5);
  if (forceRedraw || tripX10 != prevTripX10) {
    prevTripX10 = tripX10;
    sprintf(buf, "%.1f", tripOdo);
    drawSmoothField(20, 238, 200, 34, buf, activeAmber, MC_DATUM, false);
  }

  if (forceRedraw || totalOdo != prevOdo) {
    prevOdo = totalOdo;
    sprintf(buf, "%06ld", totalOdo);
    drawSmoothField(20, 278, 200, 34, buf, activeAmber, MC_DATUM, false);
  }
}

void applyBrightnessMode() {
  activeAmber = lightsOn ? COL_AMBER_NITE : COL_AMBER_DAY;
  ledcWrite(0, lightsOn ? 80 : 255);
  drawStaticLayout();
  updateValues(true);
}

void setup() {
  Serial.begin(115200);

  ledcSetup(0, 5000, 8);
  ledcAttachPin(BL_PIN, 0);
  ledcWrite(0, 255);

  tft.init();
  tft.setRotation(2);
  drawStaticLayout();
  updateValues(true);

  twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(HS_CAN_TX, HS_CAN_RX, TWAI_MODE_NORMAL);
  twai_timing_config_t t_config = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  if (twai_driver_install(&g_config, &t_config, &f_config) == ESP_OK) {
    twai_start();
  }

  if (LS_CAN.begin(MCP_ANY, CAN_33K3BPS, MCP_8MHZ) == CAN_OK) {
    LS_CAN.setMode(MCP_NORMAL);
    lsCanReady = true;
  }
}

void loop() {
  readHSCAN();
  readLSCAN();

  if (lightsOn != prevLightsOn) {
    prevLightsOn = lightsOn;
    applyBrightnessMode();
  }

  if (millis() - lastTripCalc >= 1000) {
    lastTripCalc = millis();
    if (vehicleSpeed > 0) {
      tripOdo += (vehicleSpeed / 3600.0);
    }
  }

  if (millis() - lastDraw >= 200) {
    lastDraw = millis();
    updateValues(false);
  }
}
