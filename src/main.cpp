#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <mcp_can.h>
#include <Preferences.h>

TFT_eSPI tft = TFT_eSPI();
TFT_eSprite numSpr = TFT_eSprite(&tft);
Preferences prefs;

// Піни підключення
const int MCP_CS_PIN = 5;
const int BL_PIN = 32;
const int RESET_BTN_PIN = 26;
MCP_CAN LS_CAN(MCP_CS_PIN);
bool lsCanReady = false;

// Твій точний стартовий пробіг
const long INITIAL_TOTAL_ODO = 357537;

// Кольори
#define COL_BG         0x0000
#define COL_AMBER_DAY  0xD260 // Глибокий темно-помаранчевий (день)
#define COL_AMBER_NITE 0x7920 // Приглушений темно-помаранчевий (габарити)
#define COL_RED        0xF800 // Яскраво-червоний
#define COL_GREEN      0x07E0 // Зелений для ближнього світла

// Поточні показники
int coolantTemp = 0;
float batteryVolt = 0.0;
int vehicleSpeed = 0;
int prevVehicleSpeed = 0;
double exactTotalOdo = 0.0;
long totalOdo = 0;
float tripOdo = 0.0;

// Статус освітлення та дверей
bool lightsOn = false;
bool lowBeamOn = false;
bool prevLightsOn = false;
int prevLowBeam = -1;
uint16_t activeAmber = COL_AMBER_DAY;

uint8_t doorMask = 0;     // Маска відкритих дверей з ID 0x230 байт 2
uint8_t prevDoorMask = 0xFF;

// Попередні показники
int prevCoolant = -999;
int prevVoltX10 = -999;
int prevSpeed   = -999;
long prevTripX10 = -999;
long prevOdo    = -999;

unsigned long lastDraw = 0;
unsigned long lastTripCalc = 0;
unsigned long lastTripSave = 0;
bool odoDirty = false;

unsigned long hwBtnPressStart = 0;
bool hwBtnResetDone = false;

uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

// --- ЧІТКИЙ 3D-ЛОГОТИП OPEL (2 СЕКУНДИ ПРИ СТАРТІ) ---
void drawOpelSplash() {
  tft.fillScreen(COL_BG);
  int cx = 120;
  int cy = 158;

  for (int r = 58; r >= 54; r--) {
    uint8_t val = (58 - r) * 28;
    tft.drawCircle(cx, cy, r, rgb565(val, (uint8_t)(val * 0.75f), 0));
  }

  tft.drawCircle(cx, cy, 53, rgb565(90, 95, 105));
  tft.drawCircle(cx, cy, 52, rgb565(200, 205, 215));
  for (int r = 46; r <= 51; r++) {
    tft.drawCircle(cx, cy, r, rgb565(245, 248, 255));
  }
  tft.drawCircle(cx, cy, 45, rgb565(165, 170, 180));
  tft.drawCircle(cx, cy, 44, rgb565(75, 80, 90));

  tft.setTextDatum(MC_DATUM);
  tft.setTextFont(1);
  tft.setTextSize(1);
  tft.setTextColor(COL_BG);
  tft.drawChar('O', cx - 21, cy - 44);
  tft.drawChar('P', cx - 7,  cy - 49);
  tft.drawChar('E', cx + 7,  cy - 49);
  tft.drawChar('L', cx + 21, cy - 44);
  tft.setTextDatum(TL_DATUM);

  tft.fillTriangle(cx - 76, cy - 5, cx + 24, cy - 12, cx - 10, cy + 2, COL_BG);
  tft.fillTriangle(cx + 76, cy + 5, cx - 24, cy + 12, cx + 10, cy - 2, COL_BG);

  uint16_t cLight = rgb565(255, 255, 255);
  uint16_t cMid   = rgb565(185, 192, 202);
  uint16_t cDark  = rgb565(85, 92, 105);

  tft.fillTriangle(cx - 72, cy - 4, cx + 20, cy - 10, cx + 10, cy - 4, cLight);
  tft.fillTriangle(cx - 72, cy - 4, cx + 10, cy - 4, cx - 12, cy + 1, cDark);

  tft.fillTriangle(cx + 20, cy - 10, cx + 10, cy - 4, cx - 20, cy + 10, cMid);
  tft.fillTriangle(cx + 10, cy - 4, cx - 10, cy + 4, cx - 20, cy + 10, cLight);

  tft.fillTriangle(cx - 10, cy + 4, cx + 12, cy - 1, cx + 72, cy + 4, cLight);
  tft.fillTriangle(cx - 20, cy + 10, cx - 10, cy + 4, cx + 72, cy + 4, cDark);

  tft.drawLine(cx - 72, cy - 4, cx + 20, cy - 10, cLight);
  tft.drawLine(cx + 20, cy - 10, cx + 10, cy - 4, cLight);
  tft.drawLine(cx - 20, cy + 10, cx + 72, cy + 4, cMid);
  tft.drawLine(cx - 72, cy - 4, cx - 12, cy + 1, cMid);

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

// --- МАЛЮВАННЯ АВТОМОБІЛЯ ПО ЦЕНТРУ ПРИ ВІДКРИТТІ ДВЕРЕЙ (ЗАМІСТЬ ШВИДКОСТІ) ---
void drawCarDoors(uint8_t mask) {
  // Очищуємо центральну зону між червоними лініями
  tft.fillRect(20, 56, 200, 158, COL_BG);

  int cx = 120;
  uint16_t bodyCol = activeAmber;

  // Контур кузова автомобіля зверху
  tft.drawRoundRect(cx - 28, 64, 56, 138, 14, bodyCol);
  tft.drawRoundRect(cx - 27, 65, 54, 136, 13, bodyCol);

  // Лобове скло
  tft.drawLine(cx - 21, 98, cx + 21, 98, bodyCol);
  tft.drawLine(cx - 18, 118, cx + 18, 118, bodyCol);
  tft.drawLine(cx - 21, 98, cx - 18, 118, bodyCol);
  tft.drawLine(cx + 21, 98, cx + 18, 118, bodyCol);

  // Дах і заднє скло
  tft.drawRect(cx - 18, 118, 36, 46, bodyCol);
  tft.drawLine(cx - 18, 164, cx - 21, 182, bodyCol);
  tft.drawLine(cx + 18, 164, cx + 21, 182, bodyCol);
  tft.drawLine(cx - 21, 182, cx + 21, 182, bodyCol);

  // Дзеркала
  tft.drawRoundRect(cx - 36, 100, 8, 5, 2, bodyCol);
  tft.drawRoundRect(cx + 28, 100, 8, 5, 2, bodyCol);

  // Розбір бітів дверей (0x40 = водійська FL, 0x20 = пасажирська FR, 0x10 = задня ліва RL, 0x08 = задня права RR, 0x04 = багажник)
  bool dFL = (mask & 0x40);
  bool dFR = (mask & 0x20);
  bool dRL = (mask & 0x10);
  bool dRR = (mask & 0x08);
  bool dTrunk = (mask & 0x04);

  if (dFL) {
    tft.fillRect(cx - 29, 108, 4, 34, COL_BG);
    tft.drawLine(cx - 28, 108, cx - 58, 130, COL_RED);
    tft.drawLine(cx - 28, 111, cx - 55, 133, COL_RED);
    tft.drawLine(cx - 58, 130, cx - 55, 133, COL_RED);
  }
  if (dFR) {
    tft.fillRect(cx + 26, 108, 4, 34, COL_BG);
    tft.drawLine(cx + 28, 108, cx + 58, 130, COL_RED);
    tft.drawLine(cx + 28, 111, cx + 55, 133, COL_RED);
    tft.drawLine(cx + 58, 130, cx + 55, 133, COL_RED);
  }
  if (dRL) {
    tft.fillRect(cx - 29, 144, 4, 30, COL_BG);
    tft.drawLine(cx - 28, 144, cx - 56, 164, COL_RED);
    tft.drawLine(cx - 28, 147, cx - 53, 167, COL_RED);
    tft.drawLine(cx - 56, 164, cx - 53, 167, COL_RED);
  }
  if (dRR) {
    tft.fillRect(cx + 26, 144, 4, 30, COL_BG);
    tft.drawLine(cx + 28, 144, cx + 56, 164, COL_RED);
    tft.drawLine(cx + 28, 147, cx + 53, 167, COL_RED);
    tft.drawLine(cx + 56, 164, cx + 53, 167, COL_RED);
  }
  if (dTrunk) {
    tft.fillRect(cx - 18, 200, 36, 4, COL_BG);
    tft.drawLine(cx - 18, 190, cx - 22, 208, COL_RED);
    tft.drawLine(cx + 18, 190, cx + 22, 208, COL_RED);
    tft.drawLine(cx - 22, 208, cx + 22, 208, COL_RED);
  }
}

void saveOdoToMemory() {
  prefs.putFloat("tripOdo", tripOdo);
  prefs.putDouble("totalOdo", exactTotalOdo);
  odoDirty = false;
  lastTripSave = millis();
}

void resetTripCounter() {
  tripOdo = 0.0f;
  prevTripX10 = -999;
  saveOdoToMemory();
}

// --- ПАРСИНГ 100% ПЕРЕВІРЕНИХ ПАКЕТІВ LS-CAN (33.3 кбіт/с) ---
void readLSCAN() {
  if (!lsCanReady) return;
  long unsigned int rxId;
  unsigned char len = 0;
  unsigned char buf[8];

  while (LS_CAN.checkReceive() == CAN_MSGAVAIL) {
    LS_CAN.readMsgBuf(&rxId, &len, buf);
    uint32_t id = rxId & 0x1FFFFFFF;

    switch (id) {
      case 0x108: // Швидкість автомобіля (байти 4-5)
        if (len >= 6) {
          uint16_t rawSpd = ((uint16_t)buf[4] << 8) | buf[5];
          vehicleSpeed = rawSpd / 128;
        }
        break;

      case 0x145: // Температура ОЖ двигуна (байт 3 - 40)
        if (len >= 4) {
          int t = (int)buf[3] - 40;
          if (t > -30 && t < 150) coolantTemp = t;
        }
        break;

      case 0x230: // Статус відкритих дверей (байт 2: 0x40 = водійська дверка)
        if (len >= 3) {
          doorMask = buf[2] & 0x7C; // Біти дверей та багажника
        }
        break;

      case 0x305: // Ближнє світло та габарити (байт 2: біт 0x80)
        if (len >= 3) {
          bool beam = ((buf[2] & 0x80) != 0);
          lightsOn = beam;
          lowBeamOn = beam;
        }
        break;

      case 0x500: // Реальна напруга бортової мережі АКБ (байт 1 * 0.128 В)
        if (len >= 2 && buf[1] > 60 && buf[1] < 140) {
          batteryVolt = buf[1] * 0.128f;
        }
        break;
    }
  }
}

void checkHardwareResetButton() {
  if (digitalRead(RESET_BTN_PIN) == LOW) {
    if (hwBtnPressStart == 0) {
      hwBtnPressStart = millis();
      hwBtnResetDone = false;
    } else if (!hwBtnResetDone && (millis() - hwBtnPressStart >= 1500)) {
      hwBtnResetDone = true;
      resetTripCounter();
    }
  } else {
    hwBtnPressStart = 0;
    hwBtnResetDone = false;
  }
}

void drawStaticLayout() {
  tft.fillScreen(COL_BG);

  drawGradientLine(44);
  drawGradientLine(223);

  if (doorMask == 0) {
    tft.setTextDatum(MC_DATUM);
    tft.setFreeFont(&FreeSansBold9pt7b);
    tft.setTextColor(activeAmber, COL_BG);
    tft.drawString("km/h", 120, 196);
    tft.setTextDatum(TL_DATUM);
  }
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

  // 1. Температура ОЖ
  if (forceRedraw || coolantTemp != prevCoolant) {
    prevCoolant = coolantTemp;
    uint16_t tempCol = (coolantTemp >= 112) ? COL_RED : activeAmber;
    drawThermometerIcon(12, 13, tempCol);
    sprintf(buf, "%d", coolantTemp);
    drawSmoothField(31, 9, 48, 26, buf, tempCol, ML_DATUM, 12);
  }

  // 2. Зелена фара ближнього світла
  if (forceRedraw || (int)lowBeamOn != prevLowBeam) {
    prevLowBeam = (int)lowBeamOn;
    drawLowBeamIcon(105, 12, lowBeamOn);
  }

  // 3. Напруга АКБ
  int voltX10 = (int)(batteryVolt * 10.0 + 0.5);
  if (forceRedraw || voltX10 != prevVoltX10) {
    prevVoltX10 = voltX10;
    uint16_t voltCol = (batteryVolt > 5.0 && (batteryVolt < 12.0 || batteryVolt > 15.2)) ? COL_RED : activeAmber;
    sprintf(buf, "%.1f", batteryVolt);
    drawSmoothField(150, 9, 54, 26, buf, voltCol, MR_DATUM, 12);
    drawBatteryIcon(208, 14, voltCol);
  }

  // 4. Центральна зона: якщо відкриті двері -> малюємо машинку; якщо закриті -> швидкість
  if (forceRedraw || doorMask != prevDoorMask) {
    bool wasOpen = (prevDoorMask != 0);
    bool isOpen = (doorMask != 0);
    prevDoorMask = doorMask;

    if (isOpen) {
      drawCarDoors(doorMask);
    } else {
      if (wasOpen) {
        // Стираємо машинку та повертаємо підпис km/h і швидкість
        tft.fillRect(20, 56, 200, 158, COL_BG);
        tft.setTextDatum(MC_DATUM);
        tft.setFreeFont(&FreeSansBold9pt7b);
        tft.setTextColor(activeAmber, COL_BG);
        tft.drawString("km/h", 120, 196);
        tft.setTextDatum(TL_DATUM);
      }
      prevSpeed = -999; // Примусово вивести швидкість
    }
  }

  if (doorMask == 0 && (forceRedraw || vehicleSpeed != prevSpeed)) {
    prevSpeed = vehicleSpeed;
    sprintf(buf, "%d", vehicleSpeed);
    drawSmoothField(20, 88, 200, 84, buf, activeAmber, MC_DATUM, 8);
  }

  // 5. Нижній блок: добовий та загальний пробіги
  long tripX10 = (long)(tripOdo * 10.0 + 0.5);
  if (forceRedraw || tripX10 != prevTripX10) {
    prevTripX10 = tripX10;
    sprintf(buf, "%.1f", tripOdo);
    drawSmoothField(32, 238, 176, 34, buf, activeAmber, MC_DATUM, 18);
  }

  totalOdo = (long)exactTotalOdo;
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

  pinMode(RESET_BTN_PIN, INPUT_PULLUP);

  prefs.begin("bc_opel", false);
  tripOdo = prefs.getFloat("tripOdo", 0.0f);
  exactTotalOdo = prefs.getDouble("totalOdo", (double)INITIAL_TOTAL_ODO);

  ledcSetup(0, 5000, 8);
  ledcAttachPin(BL_PIN, 0);
  ledcWrite(0, 0);

  tft.init();
  tft.setRotation(2);
  tft.fillScreen(COL_BG);
  delay(50);

  ledcWrite(0, 255);
  drawOpelSplash();

  drawStaticLayout();
  updateValues(true);

  if (LS_CAN.begin(MCP_ANY, CAN_33K3BPS, MCP_8MHZ) == CAN_OK) {
    LS_CAN.setMode(MCP_NORMAL);
    lsCanReady = true;
  }
}

void loop() {
  readLSCAN();
  checkHardwareResetButton();

  if (lightsOn != prevLightsOn) {
    prevLightsOn = lightsOn;
    applyBrightnessMode();
  }

  if (millis() - lastTripCalc >= 1000) {
    lastTripCalc = millis();
    if (vehicleSpeed > 0) {
      double distKm = vehicleSpeed / 3600.0;
      tripOdo += (float)distKm;
      exactTotalOdo += distKm;
      odoDirty = true;
    }
  }

  if (odoDirty) {
    if ((vehicleSpeed == 0 && prevVehicleSpeed > 0) || (millis() - lastTripSave >= 10000)) {
      saveOdoToMemory();
    }
  }
  prevVehicleSpeed = vehicleSpeed;

  if (millis() - lastDraw >= 200) {
    lastDraw = millis();
    updateValues(false);
  }
}

