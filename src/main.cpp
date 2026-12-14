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

// Кольори
#define COL_BG         0x0000
#define COL_AMBER_DAY  0xD260 // Глибокий темно-помаранчевий (день)
#define COL_AMBER_NITE 0x7920 // Приглушений темно-помаранчевий (габарити)
#define COL_RED        0xF800 // Яскраво-червоний
#define COL_GREEN      0x07E0 // Зелений для ближнього світла

// Поточні показники (демо для перевірки на столі)
int coolantTemp = 93;
float batteryVolt = 13.8;
int vehicleSpeed = 128;
long totalOdo = 426876;
float tripOdo = 37.2;

// Статус освітлення
bool lightsOn = false;     // Габарити (для притухання підсвітки)
bool lowBeamOn = true;     // Ближнє світло (зелений індикатор по центру)
bool prevLightsOn = false;
int prevLowBeam = -1;
uint16_t activeAmber = COL_AMBER_DAY;

// Попередні показники
int prevCoolant = -999;
int prevVoltX10 = -999;
int prevSpeed   = -999;
long prevTripX10 = -999;
long prevOdo    = -999;

unsigned long lastDraw = 0;
unsigned long lastTripCalc = 0;

// Середня іконка термометра (під проміжний шрифт ~14pt)
void drawThermometerIcon(int x, int y, uint16_t col) {
  tft.drawRoundRect(x + 3, y, 6, 15, 3, col);
  tft.fillCircle(x + 6, y + 16, 4, col);
  tft.fillRect(x + 5, y + 5, 2, 11, col);
  tft.drawFastHLine(x + 11, y + 3, 3, col);
  tft.drawFastHLine(x + 11, y + 7, 3, col);
  tft.drawFastHLine(x + 11, y + 11, 3, col);
}

// Середня іконка акумулятора (під проміжний шрифт ~14pt)
void drawBatteryIcon(int x, int y, uint16_t col) {
  tft.drawRoundRect(x, y + 3, 22, 14, 2, col);
  tft.fillRect(x + 3, y, 4, 3, col);
  tft.fillRect(x + 15, y, 4, 3, col);
  tft.drawFastHLine(x + 13, y + 10, 5, col);
  tft.drawFastVLine(x + 15, y + 8, 5, col);
  tft.drawFastHLine(x + 4, y + 10, 4, col);
}

// Класична штатна контурна іконка ближнього світла Opel (як на шкалі приладів)
void drawLowBeamIcon(int x, int y, bool active) {
  if (!active) {
    tft.fillRect(x, y, 30, 22, COL_BG);
    return;
  }
  uint16_t col = COL_GREEN;

  // Контур рефлектора фари (гладка парабола праворуч + вертикальна лінза)
  tft.drawFastVLine(x + 15, y + 2, 17, col);
  tft.drawFastVLine(x + 16, y + 2, 17, col);

  // Верхня та нижня дуги корпусу фари
  tft.drawLine(x + 16, y + 2, x + 22, y + 3, col);
  tft.drawLine(x + 22, y + 3, x + 25, y + 7, col);
  tft.drawLine(x + 25, y + 7, x + 25, y + 13, col);
  tft.drawLine(x + 25, y + 13, x + 22, y + 17, col);
  tft.drawLine(x + 22, y + 17, x + 16, y + 18, col);

  // Внутрішній контур для товщини лінії
  tft.drawLine(x + 16, y + 3, x + 21, y + 4, col);
  tft.drawLine(x + 21, y + 4, x + 24, y + 8, col);
  tft.drawLine(x + 24, y + 8, x + 24, y + 12, col);
  tft.drawLine(x + 24, y + 12, x + 21, y + 16, col);
  tft.drawLine(x + 21, y + 16, x + 16, y + 17, col);

  // 3 чіткі похилі промені ближнього світла ліворуч
  for (int i = 0; i < 3; i++) {
    int yRight = y + 4 + i * 5;
    int yLeft  = yRight + 3;
    tft.drawLine(x + 2, yLeft, x + 12, yRight, col);
    tft.drawLine(x + 2, yLeft + 1, x + 12, yRight + 1, col);
  }
}

// Пряма товста червона лінія з плавним згасанням до країв
void drawGradientLine(int yBase) {
  int thickness = 5;
  int xStart = 10;
  int xEnd = 230;
  int center = 120;
  int halfWidth = (xEnd - xStart) / 2;

  for (int x = xStart; x <= xEnd; x++) {
    float dist = (float)abs(x - center) / (float)halfWidth;
    uint8_t red5Bit = (uint8_t)(31.0 * (1.0 - 0.84 * dist * dist));
    uint16_t col = (red5Bit << 11);

    for (int t = 0; t < thickness; t++) {
      if ((x == xStart || x == xEnd) && (t == 0 || t == thickness - 1)) continue;
      tft.drawPixel(x, yBase + t, col);
    }
  }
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
      lowBeamOn = ((buf[1] & 0x04) != 0);
    } else if (rxId == 0x510) {
      totalOdo = ((long)buf[1] << 16) | ((long)buf[2] << 8) | buf[3];
    }
  }
}

void drawStaticLayout() {
  tft.fillScreen(COL_BG);

  drawGradientLine(44);
  drawGradientLine(223);

  tft.setTextDatum(MC_DATUM);
  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setTextColor(activeAmber, COL_BG);
  tft.drawString("km/h", 120, 196);
  tft.setTextDatum(TL_DATUM);
}

// fontSize: 14 = FONT4 (~14pt), 18 = FreeSansBold18pt, 8 = FONT8
void drawSmoothField(int x, int y, int w, int h, const char* text, uint16_t color, uint8_t datum, int fontSize) {
  numSpr.createSprite(w, h);
  numSpr.fillSprite(COL_BG);
  numSpr.setTextColor(color, COL_BG);
  numSpr.setTextDatum(datum);

  if (fontSize == 8) {
    numSpr.setTextFont(8);
  } else if (fontSize == 18) {
    numSpr.setFreeFont(&FreeSansBold18pt7b);
  } else {
    numSpr.setTextFont(4); // Проміжний розмір ~14pt (26px)
  }

  int tx = (datum == MC_DATUM) ? (w / 2) : ((datum == MR_DATUM) ? w : 0);
  int ty = h / 2;
  numSpr.drawString(text, tx, ty);
  numSpr.pushSprite(x, y);
  numSpr.deleteSprite();
}

void updateValues(bool forceRedraw) {
  char buf[16];

  // 1. Лівий верхній кут: Температура ОЖ (~14pt)
  if (forceRedraw || coolantTemp != prevCoolant) {
    prevCoolant = coolantTemp;
    uint16_t tempCol = (coolantTemp >= 112) ? COL_RED : activeAmber;
    drawThermometerIcon(10, 12, tempCol);
    sprintf(buf, "%d", coolantTemp);
    drawSmoothField(31, 9, 54, 28, buf, tempCol, ML_DATUM, 14);
  }

  // 2. Центр зверху: Штатна контурна зелена фара ближнього світла
  if (forceRedraw || (int)lowBeamOn != prevLowBeam) {
    prevLowBeam = (int)lowBeamOn;
    drawLowBeamIcon(105, 12, lowBeamOn);
  }

  // 3. Правий верхній кут: Заряд АКБ (~14pt)
  int voltX10 = (int)(batteryVolt * 10.0 + 0.5);
  if (forceRedraw || voltX10 != prevVoltX10) {
    prevVoltX10 = voltX10;
    uint16_t voltCol = (batteryVolt > 5.0 && (batteryVolt < 12.2 || batteryVolt > 15.2)) ? COL_RED : activeAmber;
    sprintf(buf, "%.1f", batteryVolt);
    drawSmoothField(144, 9, 58, 28, buf, voltCol, MR_DATUM, 14);
    drawBatteryIcon(206, 13, voltCol);
  }

  // 4. Центр: Велика швидкість (FONT 8)
  if (forceRedraw || vehicleSpeed != prevSpeed) {
    prevSpeed = vehicleSpeed;
    sprintf(buf, "%d", vehicleSpeed);
    drawSmoothField(20, 88, 200, 84, buf, activeAmber, MC_DATUM, 8);
  }

  // 5. Низ (верхній рядок): Добовий пробіг (18pt)
  long tripX10 = (long)(tripOdo * 10.0 + 0.5);
  if (forceRedraw || tripX10 != prevTripX10) {
    prevTripX10 = tripX10;
    sprintf(buf, "%.1f", tripOdo);
    drawSmoothField(32, 238, 176, 34, buf, activeAmber, MC_DATUM, 18);
  }

  // 6. Низ (нижній рядок): Загальний одометр (18pt)
  if (forceRedraw || totalOdo != prevOdo) {
    prevOdo = totalOdo;
    sprintf(buf, "%06ld", totalOdo);
    drawSmoothField(32, 278, 176, 34, buf, activeAmber, MC_DATUM, 18);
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
