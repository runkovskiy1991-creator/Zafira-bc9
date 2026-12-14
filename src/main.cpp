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

// Кольори основного інтерфейсу
#define COL_BG         0x0000
#define COL_AMBER_DAY  0xD260 // Глибокий темно-помаранчевий (день)
#define COL_AMBER_NITE 0x7920 // Приглушений темно-помаранчевий (габарити)
#define COL_RED        0xF800 // Яскраво-червоний
#define COL_GREEN      0x07E0 // Зелений для ближнього світла

// Поточні показники
int coolantTemp = 93;
float batteryVolt = 13.8;
int vehicleSpeed = 128;
long totalOdo = 426876;
float tripOdo = 37.2;

// Статус освітлення
bool lightsOn = false;
bool lowBeamOn = true;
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

// Допоміжна функція конвертації RGB у 16-бітний колір дисплея
uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

// --- 3D-ЛОГОТИП OPEL ІЗ ЗОЛОТИСТИМ СЯЙВОМ ТА ХРОМОВАНОЮ БЛИСКАВКОЮ (2 СЕКУНДИ) ---
void drawOpelSplash() {
  tft.fillScreen(COL_BG);
  int cx = 120;
  int cy = 160;

  // 1. М'яке жовто-золотисте сяйво навколо кільця (радіус 52..82 px)
  for (int r = 82; r >= 52; r--) {
    float k = (float)(82 - r) / 30.0f; // 0.0 на краю -> 1.0 біля кільця
    uint8_t red   = (uint8_t)(175.0f * k * k);
    uint8_t green = (uint8_t)(155.0f * k * k);
    uint8_t blue  = (uint8_t)(15.0f * k * k);
    tft.drawCircle(cx, cy, r, rgb565(red, green, blue));
  }

  // Внутрішнє легке світіння всередині кільця (радіус 32..44 px)
  for (int r = 32; r <= 44; r++) {
    float k = (float)(r - 32) / 12.0f;
    uint8_t red   = (uint8_t)(110.0f * k * k);
    uint8_t green = (uint8_t)(95.0f * k * k);
    tft.drawCircle(cx, cy, r, rgb565(red, green, 0));
  }

  // 2. Об'ємне сріблясто-хромоване кільце (радіус 44..54 px)
  tft.drawCircle(cx, cy, 54, rgb565(70, 75, 80));
  tft.drawCircle(cx, cy, 53, rgb565(180, 185, 195));
  for (int r = 46; r <= 52; r++) {
    tft.drawCircle(cx, cy, r, rgb565(235, 240, 245)); // Світлий метал під написи
  }
  tft.drawCircle(cx, cy, 45, rgb565(150, 155, 165));
  tft.drawCircle(cx, cy, 44, rgb565(55, 60, 65));

  // 3. Чорні літери "O P E L" зверху по дузі кільця (як на фото)
  tft.setTextDatum(MC_DATUM);
  tft.setTextFont(1);
  tft.setTextSize(1);
  tft.setTextColor(COL_BG);
  tft.drawChar('O', cx - 22, cy - 43);
  tft.drawChar('P', cx - 8,  cy - 49);
  tft.drawChar('E', cx + 8,  cy - 49);
  tft.drawChar('L', cx + 22, cy - 43);
  tft.setTextDatum(TL_DATUM);

  // 4. Об'ємна Z-подібна хромована блискавка Opel (з темною тінню та світлою гранню)
  uint16_t chromeLight = rgb565(248, 250, 255);
  uint16_t chromeMid   = rgb565(175, 182, 192);
  uint16_t chromeDark  = rgb565(75, 82, 92);

  // Чорна підкладка під блискавку для чіткого відділення від кільця
  tft.fillTriangle(cx - 72, cy - 5, cx + 22, cy - 11, cx - 10, cy + 1, COL_BG);
  tft.fillTriangle(cx + 72, cy + 5, cx - 22, cy + 11, cx + 10, cy - 1, COL_BG);

  // Верхній клин блискавки (ліворуч -> центр-право)
  // Світла верхня грань
  tft.fillTriangle(cx - 70, cy - 4, cx + 20, cy - 10, cx + 10, cy - 4, chromeLight);
  // Темна нижня грань (3D-об'єм)
  tft.fillTriangle(cx - 70, cy - 4, cx + 10, cy - 4, cx - 12, cy + 1, chromeDark);

  // Центральна перемичка блискавки
  tft.fillTriangle(cx + 20, cy - 10, cx + 10, cy - 4, cx - 20, cy + 10, chromeMid);
  tft.fillTriangle(cx + 10, cy - 4, cx - 10, cy + 4, cx - 20, cy + 10, chromeLight);

  // Нижній клин блискавки (центр-ліво -> праворуч)
  // Світла верхня грань
  tft.fillTriangle(cx - 10, cy + 4, cx + 12, cy - 1, cx + 70, cy + 4, chromeLight);
  // Темна нижня грань
  tft.fillTriangle(cx - 20, cy + 10, cx - 10, cy + 4, cx + 70, cy + 4, chromeDark);

  // Тонкий світлий блік по контуру блискавки
  tft.drawLine(cx - 70, cy - 4, cx + 20, cy - 10, chromeLight);
  tft.drawLine(cx - 20, cy + 10, cx + 70, cy + 4, chromeDark);

  delay(2000);
}

void drawThermometerIcon(int x, int y, uint16_t col) {
  tft.drawRoundRect(x + 3, y, 5, 13, 2, col);
  tft.fillCircle(x + 5, y + 14, 4, col);
  tft.fillRect(x + 4, y + 5, 3, 9, col);
  tft.drawFastHLine(x + 9, y + 2, 3, col);
  tft.drawFastHLine(x + 9, y + 6, 3, col);
  tft.drawFastHLine(x + 9, y + 10, 3, col);
}

void drawBatteryIcon(int x, int y, uint16_t col) {
  tft.drawRect(x, y + 3, 20, 12, col);
  tft.fillRect(x + 3, y, 4, 3, col);
  tft.fillRect(x + 13, y, 4, 3, col);
  tft.drawFastHLine(x + 12, y + 8, 5, col);
  tft.drawFastVLine(x + 14, y + 6, 5, col);
  tft.drawFastHLine(x + 3, y + 8, 4, col);
}

void drawLowBeamIcon(int x, int y, bool active) {
  if (!active) {
    tft.fillRect(x, y, 30, 22, COL_BG);
    return;
  }
  uint16_t col = COL_GREEN;

  tft.drawFastVLine(x + 15, y + 2, 17, col);
  tft.drawFastVLine(x + 16, y + 2, 17, col);

  tft.drawLine(x + 16, y + 2, x + 22, y + 3, col);
  tft.drawLine(x + 22, y + 3, x + 25, y + 7, col);
  tft.drawLine(x + 25, y + 7, x + 25, y + 13, col);
  tft.drawLine(x + 25, y + 13, x + 22, y + 17, col);
  tft.drawLine(x + 22, y + 17, x + 16, y + 18, col);

  tft.drawLine(x + 16, y + 3, x + 21, y + 4, col);
  tft.drawLine(x + 21, y + 4, x + 24, y + 8, col);
  tft.drawLine(x + 24, y + 8, x + 24, y + 12, col);
  tft.drawLine(x + 24, y + 12, x + 21, y + 16, col);
  tft.drawLine(x + 21, y + 16, x + 16, y + 17, col);

  for (int i = 0; i < 3; i++) {
    int yRight = y + 4 + i * 5;
    int yLeft  = yRight + 3;
    tft.drawLine(x + 2, yLeft, x + 12, yRight, col);
    tft.drawLine(x + 2, yLeft + 1, x + 12, yRight + 1, col);
  }
}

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
    numSpr.setFreeFont(&FreeSansBold12pt7b);
  }

  int tx = (datum == MC_DATUM) ? (w / 2) : ((datum == MR_DATUM) ? w : 0);
  int ty = h / 2;
  numSpr.drawString(text, tx, ty);
  numSpr.pushSprite(x, y);
  numSpr.deleteSprite();
}

void updateValues(bool forceRedraw) {
  char buf[16];

  // 1. Лівий верхній кут: Температура ОЖ (12pt)
  if (forceRedraw || coolantTemp != prevCoolant) {
    prevCoolant = coolantTemp;
    uint16_t tempCol = (coolantTemp >= 112) ? COL_RED : activeAmber;
    drawThermometerIcon(12, 13, tempCol);
    sprintf(buf, "%d", coolantTemp);
    drawSmoothField(31, 9, 48, 26, buf, tempCol, ML_DATUM, 12);
  }

  // 2. Центр зверху: Зелений індикатор ближнього світла
  if (forceRedraw || (int)lowBeamOn != prevLowBeam) {
    prevLowBeam = (int)lowBeamOn;
    drawLowBeamIcon(105, 12, lowBeamOn);
  }

  // 3. Правий верхній кут: Заряд АКБ (12pt)
  int voltX10 = (int)(batteryVolt * 10.0 + 0.5);
  if (forceRedraw || voltX10 != prevVoltX10) {
    prevVoltX10 = voltX10;
    uint16_t voltCol = (batteryVolt > 5.0 && (batteryVolt < 12.2 || batteryVolt > 15.2)) ? COL_RED : activeAmber;
    sprintf(buf, "%.1f", batteryVolt);
    drawSmoothField(150, 9, 54, 26, buf, voltCol, MR_DATUM, 12);
    drawBatteryIcon(208, 14, voltCol);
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

  // 3D-логотип Opel із сяйвом (2 секунди при ввімкненні)
  drawOpelSplash();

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
