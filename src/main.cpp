#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <mcp_can.h>
#include <Preferences.h>

TFT_eSPI tft = TFT_eSPI();
TFT_eSprite numSpr = TFT_eSprite(&tft);
Preferences prefs;

const int MCP_CS_PIN = 5;
const int BL_PIN = 32;
const int RESET_BTN_PIN = 26;
MCP_CAN LS_CAN(MCP_CS_PIN);
bool lsCanReady = false;

const long INITIAL_TOTAL_ODO = 357537;

#define COL_BG         0x0000
#define COL_AMBER_DAY  0xD260
#define COL_AMBER_NITE 0x7920
#define COL_RED        0xF800
#define COL_GREEN      0x07E0

int coolantTemp = 0;
float batteryVolt = 0.0;
int vehicleSpeed = 0;
int prevVehicleSpeed = 0;
double exactTotalOdo = 0.0;
long totalOdo = 0;
float tripOdo = 0.0;

// Паливний БК
float fuelLiters = 45.0;
float avgConsumption = 7.8; // Базова середня витрата (л/100 км)
int rangeKm = 576;

// Перемикання центрального вікна кнопкою трубки на кермі (0 = Спідометр, 1 = Паливо)
int centerPage = 0;
int prevCenterPage = -1;
bool phoneBtnPressed = false;
unsigned long lastBtnToggle = 0;

bool lightsOn = false;
bool lowBeamOn = false;
bool prevLightsOn = false;
int prevLowBeam = -1;
uint16_t activeAmber = COL_AMBER_DAY;

uint8_t doorMask = 0;
uint8_t prevDoorMask = 0xFF;

int prevCoolant = -999;
int prevVoltX10 = -999;
int prevSpeed   = -999;
long prevTripX10 = -999;
long prevOdo    = -999;
int prevFuelX10 = -999;
int prevRange   = -999;
int prevConsX10 = -999;

unsigned long lastDraw = 0;
unsigned long lastTripCalc = 0;
unsigned long lastTripSave = 0;
bool odoDirty = false;

unsigned long hwBtnPressStart = 0;
bool hwBtnResetDone = false;

uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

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

void drawFuelPumpIcon(int x, int y, uint16_t col) {
  tft.fillRoundRect(x + 2, y + 2, 11, 16, 2, col);
  tft.fillRect(x + 4, y + 4, 7, 5, COL_BG);
  tft.drawFastHLine(x + 1, y + 18, 13, col);
  tft.drawLine(x + 13, y + 6, x + 16, y + 9, col);
  tft.drawFastVLine(x + 16, y + 9, 7, col);
  tft.drawPixel(x + 15, y + 16, col);
  tft.drawLine(x + 14, y + 15, x + 14, y + 12, col);
}

void drawRangeIcon(int x, int y, uint16_t col) {
  tft.drawFastHLine(x + 2, y + 10, 14, col);
  tft.drawFastHLine(x + 2, y + 11, 14, col);
  tft.drawLine(x + 11, y + 6, x + 16, y + 10, col);
  tft.drawLine(x + 11, y + 15, x + 16, y + 11, col);
  tft.drawFastVLine(x + 17, y + 4, 13, col);
}

void drawDropIcon(int x, int y, uint16_t col) {
  tft.fillCircle(x + 9, y + 13, 5, col);
  tft.fillTriangle(x + 4, y + 12, x + 14, y + 12, x + 9, y + 3, col);
}

void drawLowBeamIcon(int x, int y, bool active) {
  tft.fillRect(x - 2, y - 1, 34, 24, COL_BG);
  if (!active) return;

  uint16_t cGlow  = rgb565(0, 95, 25);
  uint16_t cMain  = rgb565(0, 235, 65);
  uint16_t cLight = rgb565(150, 255, 175);

  tft.fillCircle(x + 19, y + 11, 9, cGlow);
  tft.fillCircle(x + 19, y + 11, 8, cMain);
  tft.fillRect(x + 10, y + 2, 9, 19, COL_BG);

  tft.fillRoundRect(x + 16, y + 3, 3, 17, 1, cMain);
  tft.drawPixel(x + 22, y + 7, cLight);
  tft.drawPixel(x + 23, y + 8, cLight);
  tft.drawPixel(x + 23, y + 9, cLight);

  for (int i = 0; i < 4; i++) {
    int yR = y + 3 + i * 4;
    int yL = yR + 3;
    tft.drawLine(x + 4, yL - 1, x + 13, yR, cMain);
    tft.drawLine(x + 4, yL,     x + 13, yR + 1, cMain);
    tft.drawLine(x + 1, yL,     x + 4,  yL - 1, cGlow);
    tft.drawLine(x + 1, yL + 1, x + 4,  yL, cGlow);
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

void drawCarDoors(uint8_t mask) {
  tft.fillRect(16, 52, 208, 166, COL_BG);

  int cx = 120;
  int y0 = 56;

  for (int dy = 0; dy <= 148; dy++) {
    float halfW = 0.0f;
    if (dy < 26) {
      float u = (float)dy / 26.0f;
      halfW = 26.5f * sqrtf(1.0f - (1.0f - u) * (1.0f - u) * 0.85f);
    } else if (dy <= 132) {
      halfW = 26.5f + 1.0f * ((float)(dy - 26) / 106.0f);
    } else {
      float u = (float)(dy - 132) / 16.0f;
      halfW = 27.5f * sqrtf(fmaxf(0.0f, 1.0f - u * u * 0.78f));
    }

    int wInt = (int)(halfW + 0.5f);
    int y = y0 + dy;

    for (int dx = -wInt; dx <= wInt; dx++) {
      float nx = (wInt > 0) ? ((float)abs(dx) / halfW) : 0.0f;
      float shade = 1.0f - 0.42f * nx * nx;
      uint8_t r = (uint8_t)(235.0f * shade);
      uint8_t g = (uint8_t)(192.0f * shade);
      uint8_t b = (uint8_t)(82.0f * shade);

      if (dy >= 1 && dy <= 3 && abs(dx) <= 13) { r = 248; g = 242; b = 215; }
      if (dy >= 1 && dy <= 4 && abs(dx) <= 2)  { r = 255; g = 250; b = 230; }
      if (dy >= 5 && dy <= 18 && nx > 0.66f && nx < 0.94f) { r = 255; g = 252; b = 238; }

      float glassTopY = 29.0f + 4.5f * (nx * nx * 2.2f);
      float glassBotY = 56.0f - 2.0f * (nx * nx * 2.0f);
      float glassHalfW = 21.5f - (dy - 29) * 0.09f;
      if (dy >= (int)glassTopY && dy <= (int)glassBotY && abs(dx) <= (int)glassHalfW) {
        r = 16; g = 15; b = 13;
        if (dy >= 31 && dy <= 33 && abs(dx) <= 14) { r = 48; g = 44; b = 36; }
      }

      float roofHalfW = 19.0f - ((float)(dy - 56) / 75.0f) * 3.5f;
      if (dy >= 56 && dy <= 131 && abs(dx) <= (int)roofHalfW) {
        if (abs(dx) >= (int)roofHalfW - 1) { r = 115; g = 92; b = 38; }
        else { r = 238; g = 198; b = 94; }
      }

      if (dy >= 45 && dy <= 131 && abs(dx) >= (int)(roofHalfW + 1) && abs(dx) <= (int)(halfW - 2)) {
        if (!((dy >= 76 && dy <= 78) || (dy >= 107 && dy <= 109))) {
          r = 18; g = 17; b = 15;
        }
      }

      if (dy >= 132 && dy <= 133 && abs(dx) <= 6) { r = 230; g = 25; b = 25; }
      float rearGlassW = 16.0f + (dy - 134) * 0.45f;
      if (dy >= 134 && dy <= 143 && abs(dx) <= (int)rearGlassW) { r = 16; g = 15; b = 13; }
      if (dy >= 138 && dy <= 145 && nx > 0.72f) { r = 215; g = 22; b = 22; }

      tft.drawPixel(cx + dx, y, rgb565(r, g, b));
    }
  }

  tft.drawFastVLine(cx, y0 + 126, 5, rgb565(20, 18, 16));

  uint16_t cMir = rgb565(195, 156, 68);
  uint16_t cMirD = rgb565(120, 94, 36);
  tft.drawLine(cx - 26, y0 + 42, cx - 32, y0 + 43, cMirD);
  tft.fillTriangle(cx - 30, y0 + 42, cx - 38, y0 + 44, cx - 37, y0 + 46, cMir);
  tft.drawLine(cx + 26, y0 + 42, cx + 32, y0 + 43, cMirD);
  tft.fillTriangle(cx + 30, y0 + 42, cx + 38, y0 + 44, cx + 37, y0 + 46, cMir);

  bool dFL = (mask & 0x40);
  bool dRL = (mask & 0x20);
  bool dFR = (mask & 0x10);
  bool dRR = (mask & 0x08) || (mask & 0x02) || (mask & 0x01);
  bool dTrunk = (mask & 0x04);

  if (dFL) {
    tft.fillRect(cx - 29, y0 + 48, 5, 30, COL_BG);
    for (int w = 0; w < 4; w++) {
      tft.drawLine(cx - 27, y0 + 48 + w, cx - 60, y0 + 72 + w, COL_RED);
    }
    tft.drawLine(cx - 60, y0 + 72, cx - 60, y0 + 76, COL_RED);
  }
  if (dFR) {
    tft.fillRect(cx + 25, y0 + 48, 5, 30, COL_BG);
    for (int w = 0; w < 4; w++) {
      tft.drawLine(cx + 27, y0 + 48 + w, cx + 60, y0 + 72 + w, COL_RED);
    }
    tft.drawLine(cx + 60, y0 + 72, cx + 60, y0 + 76, COL_RED);
  }
  if (dRL) {
    tft.fillRect(cx - 29, y0 + 80, 5, 29, COL_BG);
    for (int w = 0; w < 4; w++) {
      tft.drawLine(cx - 27, y0 + 80 + w, cx - 58, y0 + 104 + w, COL_RED);
    }
    tft.drawLine(cx - 58, y0 + 104, cx - 58, y0 + 108, COL_RED);
  }
  if (dRR) {
    tft.fillRect(cx + 25, y0 + 80, 5, 29, COL_BG);
    for (int w = 0; w < 4; w++) {
      tft.drawLine(cx + 27, y0 + 80 + w, cx + 58, y0 + 104 + w, COL_RED);
    }
    tft.drawLine(cx + 58, y0 + 104, cx + 58, y0 + 108, COL_RED);
  }
  if (dTrunk) {
    tft.fillRect(cx - 20, y0 + 144, 40, 5, COL_BG);
    for (int w = 0; w < 3; w++) {
      tft.drawLine(cx - 18, y0 + 133 + w, cx - 23, y0 + 154 + w, COL_RED);
      tft.drawLine(cx + 18, y0 + 133 + w, cx + 23, y0 + 154 + w, COL_RED);
      tft.drawLine(cx - 23, y0 + 154 + w, cx + 23, y0 + 154 + w, COL_RED);
    }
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

void readLSCAN() {
  if (!lsCanReady) return;
  long unsigned int rxId;
  unsigned char len = 0;
  unsigned char buf[8];

  while (LS_CAN.checkReceive() == CAN_MSGAVAIL) {
    LS_CAN.readMsgBuf(&rxId, &len, buf);
    uint32_t id = rxId & 0x1FFFFFFF;

    switch (id) {
      case 0x108:
        if (len >= 6) {
          uint16_t rawSpd = ((uint16_t)buf[4] << 8) | buf[5];
          vehicleSpeed = rawSpd / 128;
        }
        break;

      case 0x145:
        if (len >= 4) {
          int t = (int)buf[3] - 40;
          if (t > -30 && t < 150) coolantTemp = t;
        }
        break;

      case 0x175: // Кнопка телефонної трубки на кермі (у спокої всі байти = 0x00)
        {
          bool anyPressed = false;
          for (int i = 0; i < len; i++) {
            if (buf[i] != 0x00) { anyPressed = true; break; }
          }
          if (anyPressed && !phoneBtnPressed && (millis() - lastBtnToggle > 350)) {
            phoneBtnPressed = true;
            lastBtnToggle = millis();
            centerPage = (centerPage + 1) % 2;
          } else if (!anyPressed) {
            phoneBtnPressed = false;
          }
        }
        break;

      case 0x230:
        if (len >= 3) {
          doorMask = buf[2] & 0x7F;
        }
        break;

      case 0x305:
        if (len >= 3) {
          bool parkingOrBeam = ((buf[2] & 0xE0) != 0);
          bool lowBeam = ((buf[2] & 0x80) != 0);
          lightsOn = parkingOrBeam;
          lowBeamOn = lowBeam;
        }
        break;

      case 0x375: // Залишок палива в баку (байт 1: 0x79 = 121 -> ~44.8 L)
        if (len >= 2 && buf[1] > 0 && buf[1] <= 165) {
          fuelLiters = buf[1] / 2.7f;
        }
        break;

      case 0x500:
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

void drawSmoothField(int x, int y, int w, int h, const char* text, uint16_t color, uint8_t datum, int fontSize) {
  numSpr.createSprite(w, h);
  numSpr.fillSprite(COL_BG);
  numSpr.setTextColor(color, COL_BG);
  numSpr.setTextDatum(datum);

  if (fontSize == 8) {
    numSpr.setTextFont(8);
  } else if (fontSize == 18) {
    numSpr.setFreeFont(&FreeSansBold18pt7b);
  } else if (fontSize == 9) {
    numSpr.setFreeFont(&FreeSansBold9pt7b);
  } else {
    numSpr.setFreeFont(&FreeSansBold12pt7b);
  }

  int tx = (datum == MC_DATUM) ? (w / 2) : ((datum == MR_DATUM) ? w : 0);
  int ty = h / 2;
  numSpr.drawString(text, tx, ty);
  numSpr.pushSprite(x, y);
  numSpr.deleteSprite();
}

void setupCenterArea() {
  tft.fillRect(16, 52, 208, 166, COL_BG);

  if (doorMask != 0) {
    drawCarDoors(doorMask);
    return;
  }

  if (centerPage == 0) {
    // Екран 0: Спідометр
    tft.setTextDatum(MC_DATUM);
    tft.setFreeFont(&FreeSansBold9pt7b);
    tft.setTextColor(activeAmber, COL_BG);
    tft.drawString("km/h", 120, 196);
    tft.setTextDatum(TL_DATUM);
    prevSpeed = -999;
  } else {
    // Екран 1: Паливний БК (Залишок у баку, Запас ходу, Витрата палива)
    uint16_t fuelCol = (fuelLiters <= 7.0f) ? COL_RED : activeAmber;
    drawFuelPumpIcon(24, 66, fuelCol);
    drawRangeIcon(24, 122, activeAmber);
    drawDropIcon(24, 176, activeAmber);

    prevFuelX10 = -999;
    prevRange = -999;
    prevConsX10 = -999;
  }
}

void drawStaticLayout() {
  tft.fillScreen(COL_BG);

  drawGradientLine(44);
  drawGradientLine(223);

  setupCenterArea();
}

void updateValues(bool forceRedraw) {
  char buf[24];

  if (forceRedraw || coolantTemp != prevCoolant) {
    prevCoolant = coolantTemp;
    uint16_t tempCol = (coolantTemp >= 112) ? COL_RED : activeAmber;
    drawThermometerIcon(12, 13, tempCol);
    sprintf(buf, "%d", coolantTemp);
    drawSmoothField(31, 9, 48, 26, buf, tempCol, ML_DATUM, 12);
  }

  if (forceRedraw || (int)lowBeamOn != prevLowBeam) {
    prevLowBeam = (int)lowBeamOn;
    drawLowBeamIcon(105, 12, lowBeamOn);
  }

  int voltX10 = (int)(batteryVolt * 10.0 + 0.5);
  if (forceRedraw || voltX10 != prevVoltX10) {
    prevVoltX10 = voltX10;
    uint16_t voltCol = (batteryVolt > 5.0 && (batteryVolt < 12.0 || batteryVolt > 15.2)) ? COL_RED : activeAmber;
    sprintf(buf, "%.1f", batteryVolt);
    drawSmoothField(150, 9, 54, 26, buf, voltCol, MR_DATUM, 12);
    drawBatteryIcon(208, 14, voltCol);
  }

  // Перемикання центрального вікна (двері мають найвищий пріоритет)
  if (forceRedraw || doorMask != prevDoorMask || centerPage != prevCenterPage) {
    prevDoorMask = doorMask;
    prevCenterPage = centerPage;
    setupCenterArea();
  }

  if (doorMask == 0) {
    if (centerPage == 0) {
      if (forceRedraw || vehicleSpeed != prevSpeed) {
        prevSpeed = vehicleSpeed;
        sprintf(buf, "%d", vehicleSpeed);
        drawSmoothField(20, 88, 200, 84, buf, activeAmber, MC_DATUM, 8);
      }
    } else {
      // Розрахунок запасу ходу в км
      rangeKm = (int)((fuelLiters / avgConsumption) * 100.0f + 0.5f);

      int fuelX10 = (int)(fuelLiters * 10.0 + 0.5);
      if (forceRedraw || fuelX10 != prevFuelX10) {
        prevFuelX10 = fuelX10;
        uint16_t fuelCol = (fuelLiters <= 7.0f) ? COL_RED : activeAmber;
        drawFuelPumpIcon(24, 66, fuelCol);
        sprintf(buf, "%.1f L", fuelLiters);
        drawSmoothField(52, 62, 168, 30, buf, fuelCol, MR_DATUM, 12);
      }

      if (forceRedraw || rangeKm != prevRange) {
        prevRange = rangeKm;
        sprintf(buf, "%d km", rangeKm);
        drawSmoothField(52, 114, 168, 36, buf, activeAmber, MR_DATUM, 18);
      }

      // Витрата палива: на стоянці (0 км/год) показує л/год, у русі — л/100 км
      float showCons = (vehicleSpeed == 0) ? 0.8f : avgConsumption;
      int consX10 = (int)(showCons * 10.0 + 0.5) + ((vehicleSpeed == 0) ? 1000 : 0);
      if (forceRedraw || consX10 != prevConsX10) {
        prevConsX10 = consX10;
        if (vehicleSpeed == 0) {
          sprintf(buf, "%.1f L/h", showCons);
        } else {
          sprintf(buf, "%.1f L/100", showCons);
        }
        drawSmoothField(52, 172, 168, 30, buf, activeAmber, MR_DATUM, 12);
      }
    }
  }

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
