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

int coolantTemp = 0;
float batteryVolt = 0.0;
int vehicleSpeed = 0;
int prevVehicleSpeed = 0;
double exactTotalOdo = 0.0;
long totalOdo = 0;
float tripOdo = 0.0;

float fuelLiters = 45.0f;
bool fuelInitialized = false;
double usedFuelLiters = 0.0;
float instConsLph = 0.8f;
float instConsL100 = 7.8f;
float avgConsumption = 7.8f;
int rangeKm = 576;

int centerPage = 0;
int prevCenterPage = -1;
bool phoneBtnPressed = false;
unsigned long lastBtnToggle = 0;

// Штатна логіка ключа, димера та сну (точно знято з відео)
uint8_t keyStateByte = 0x00;  // 0x54/0x74 = Запалювання, 0x30 = Ключ у замку, 0x20/0x00 = Ключ витягнуто
bool ignitionOn = false;
bool prevIgnitionOn = false;
bool keyInserted = false;
bool prevKeyInserted = false;

bool lightsOn = false;
bool lowBeamOn = false;
bool prevLightsOn = false;
int prevLowBeam = -1;
uint8_t dimmerRaw = 165;      // Реальний діапазон коліщатка з відео: 156 .. 171
uint8_t prevDimmerRaw = 0xFF;
uint16_t activeAmber = COL_AMBER_DAY;

uint8_t doorMask = 0;
uint8_t prevDoorMask = 0xFF;

int prevCoolant = -999;
int prevVoltX10 = -999;
int prevSpeed   = -999;
long prevTripX10 = -999;
long prevOdo    = -999;
int prevFuelX10 = -999;
int prevUsedX10 = -999;
int prevRange   = -999;
int prevAvgConsX10 = -999;
int prevInstConsX10 = -999;

unsigned long lastDraw = 0;
unsigned long lastTripCalc = 0;
unsigned long lastTripSave = 0;
bool odoDirty = false;

// Таймери синхронного сну та пробудження (як штатна приборка Zafira B)
unsigned long lastCanActivity = 0;
unsigned long idleClosedStart = 0;
bool isSleeping = false;
const unsigned long CAN_SLEEP_TIMEOUT_MS = 15000;

unsigned long hwBtnPressStart = 0;
bool hwBtnResetDone = false;

uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

int getTargetBacklight() {
  if (!lightsOn) return 255; // Вдень 100% яскравість
  // Точне калібрування під твоє коліщатко (156 .. 171 -> ШІМ 15 .. 220)
  int clamped = constrain((int)dimmerRaw, 156, 171);
  return map(clamped, 156, 171, 15, 220);
}

void drawCleanOpelLogo() {
  int cx = 120;
  int cy = 132;
  uint16_t colWhite = 0xFFFF;

  for (int r = 44; r <= 48; r++) {
    tft.drawCircle(cx, cy, r, colWhite);
  }

  tft.fillTriangle(cx - 66, cy - 8, cx + 22, cy - 11, cx - 12, cy - 1, COL_BG);
  tft.fillTriangle(cx + 66, cy + 8, cx - 22, cy + 11, cx + 12, cy + 1, COL_BG);

  tft.fillTriangle(cx - 63, cy - 5, cx + 19, cy - 8,  cx + 12, cy - 2, colWhite);
  tft.fillTriangle(cx - 63, cy - 5, cx + 12, cy - 2,  cx - 63, cy - 2, colWhite);

  tft.fillTriangle(cx + 19, cy - 8,  cx + 12, cy - 2,  cx - 19, cy + 8,  colWhite);
  tft.fillTriangle(cx + 12, cy - 2,  cx - 12, cy + 2,  cx - 19, cy + 8,  colWhite);

  tft.fillTriangle(cx - 12, cy + 2,  cx + 63, cy + 2,  cx + 63, cy + 5,  colWhite);
  tft.fillTriangle(cx - 19, cy + 8,  cx - 12, cy + 2,  cx + 63, cy + 5,  colWhite);

  tft.setFreeFont(&FreeSansBold12pt7b);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(colWhite, COL_BG);

  const char* letters = "ZAFIRA";
  int startX = cx - 75;
  int stepX  = 30;
  for (int i = 0; i < 6; i++) {
    char s[2] = { letters[i], '\0' };
    tft.drawString(s, startX + i * stepX, cy + 78);
  }
  tft.setTextDatum(TL_DATUM);
}

void drawOpelSplash() {
  tft.fillScreen(COL_BG);
  ledcWrite(0, 0);

  drawCleanOpelLogo();
  delay(40);

  int maxBl = getTargetBacklight();

  for (int step = 0; step <= 30; step++) {
    float k = (float)step / 30.0f;
    ledcWrite(0, (int)(maxBl * k * k));
    delay(20);
  }

  delay(850);

  for (int step = 30; step >= 0; step--) {
    float k = (float)step / 30.0f;
    ledcWrite(0, (int)(maxBl * k * k));
    delay(20);
  }

  tft.fillScreen(COL_BG);
  delay(60);
  ledcWrite(0, maxBl);
}
void drawThermometerIcon(int x, int y, uint16_t col) {
  tft.drawRoundRect(x + 3, y, 5, 15, 2, col);
  tft.fillCircle(x + 5, y + 16, 4, col);
  tft.fillRect(x + 4, y + 6, 3, 10, col);
  tft.drawFastHLine(x + 9, y + 3, 3, col);
  tft.drawFastHLine(x + 9, y + 7, 3, col);
  tft.drawFastHLine(x + 9, y + 11, 3, col);
}

void drawBatteryIcon(int x, int y, uint16_t col) {
  tft.drawRect(x, y + 3, 20, 14, col);
  tft.fillRect(x + 3, y, 4, 3, col);
  tft.fillRect(x + 13, y, 4, 3, col);
  tft.drawFastHLine(x + 12, y + 9, 5, col);
  tft.drawFastVLine(x + 14, y + 7, 5, col);
  tft.drawFastHLine(x + 3, y + 9, 4, col);
}

void drawLowBeamIcon(int x, int y, bool active) {
  tft.fillRect(x - 2, y - 1, 34, 24, COL_BG);
  if (!active) return;

  uint16_t cGlow  = rgb565(0, 48, 16);
  uint16_t cMain  = rgb565(0, 138, 45);
  uint16_t cLight = rgb565(55, 175, 85);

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
      float shade = 1.0f - 0.40f * nx * nx;

      uint8_t r = (uint8_t)(162.0f * shade);
      uint8_t g = (uint8_t)(172.0f * shade);
      uint8_t b = (uint8_t)(184.0f * shade);

      if (dy >= 1 && dy <= 3 && abs(dx) <= 13) { r = 225; g = 230; b = 235; }
      if (dy >= 1 && dy <= 4 && abs(dx) <= 2)  { r = 245; g = 248; b = 252; }
      if (dy >= 5 && dy <= 18 && nx > 0.66f && nx < 0.94f) { r = 242; g = 245; b = 250; }

      float glassTopY = 29.0f + 4.5f * (nx * nx * 2.2f);
      float glassBotY = 56.0f - 2.0f * (nx * nx * 2.0f);
      float glassHalfW = 21.5f - (dy - 29) * 0.09f;
      if (dy >= (int)glassTopY && dy <= (int)glassBotY && abs(dx) <= (int)glassHalfW) {
        r = 14; g = 16; b = 20;
        if (dy >= 31 && dy <= 33 && abs(dx) <= 14) { r = 42; g = 46; b = 52; }
      }

      float roofHalfW = 19.0f - ((float)(dy - 56) / 75.0f) * 3.5f;
      if (dy >= 56 && dy <= 131 && abs(dx) <= (int)roofHalfW) {
        if (abs(dx) >= (int)roofHalfW - 1) { r = 82; g = 92; b = 104; }
        else { r = 172; g = 180; b = 190; }
      }

      if (dy >= 45 && dy <= 131 && abs(dx) >= (int)(roofHalfW + 1) && abs(dx) <= (int)(halfW - 2)) {
        if (!((dy >= 76 && dy <= 78) || (dy >= 107 && dy <= 109))) {
          r = 14; g = 16; b = 20;
        }
      }

      if (dy >= 132 && dy <= 133 && abs(dx) <= 6) { r = 230; g = 25; b = 25; }
      float rearGlassW = 16.0f + (dy - 134) * 0.45f;
      if (dy >= 134 && dy <= 143 && abs(dx) <= (int)rearGlassW) { r = 14; g = 16; b = 20; }
      if (dy >= 138 && dy <= 145 && nx > 0.72f) { r = 215; g = 22; b = 22; }

      tft.drawPixel(cx + dx, y, rgb565(r, g, b));
    }
  }

  tft.drawFastVLine(cx, y0 + 126, 5, rgb565(16, 18, 22));

  uint16_t cMir  = rgb565(132, 142, 154);
  uint16_t cMirD = rgb565(82, 92, 104);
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
  prefs.putDouble("usedFuel", usedFuelLiters);
  prefs.putFloat("avgCons", avgConsumption);
  odoDirty = false;
  lastTripSave = millis();
}

void resetTripCounter() {
  tripOdo = 0.0f;
  usedFuelLiters = 0.0;
  avgConsumption = 7.8f;
  prevTripX10 = -999;
  prevUsedX10 = -999;
  prevAvgConsX10 = -999;
  saveOdoToMemory();
}

void readLSCAN() {
  if (!lsCanReady) return;
  long unsigned int rxId;
  unsigned char len = 0;
  unsigned char buf[8];

  while (LS_CAN.checkReceive() == CAN_MSGAVAIL) {
    lastCanActivity = millis();
    LS_CAN.readMsgBuf(&rxId, &len, buf);
    uint32_t id = rxId & 0x1FFFFFFF;

    switch (id) {
      case 0x108:
        if (len >= 6) {
          uint16_t rawSpd = ((uint16_t)buf[4] << 8) | buf[5];
          vehicleSpeed = rawSpd / 128;

          if (vehicleSpeed >= 5) {
            float estLph = 1.2f + (vehicleSpeed * 0.068f);
            instConsLph = instConsLph * 0.85f + estLph * 0.15f;
            float curL100 = (instConsLph / (float)vehicleSpeed) * 100.0f;
            instConsL100 = instConsL100 * 0.85f + curL100 * 0.15f;
            avgConsumption = avgConsumption * 0.995f + curL100 * 0.005f;
          } else {
            instConsLph = 0.8f;
          }
        }
        break;

      case 0x145:
        if (len >= 4) {
          int t = (int)buf[3] - 40;
          if (t > -30 && t < 150) coolantTemp = t;
        }
        break;

      case 0x170: // Статус ключа запалювання (0x54/0x74 = Запалювання, 0x30 = Ключ у замку, 0x20 = Витягнуто)
        if (len >= 1) {
          keyStateByte = buf[0];
          ignitionOn = ((buf[0] & 0x40) != 0);
          keyInserted = ((buf[0] & 0x10) != 0);
        }
        break;

      case 0x175: // СУВОРО кнопка телефонної трубки (байт 5 == 0x50)
        if (len >= 6) {
          bool phonePressed = ((buf[5] & 0x50) == 0x50);
          if (phonePressed && !phoneBtnPressed && (millis() - lastBtnToggle > 400)) {
            phoneBtnPressed = true;
            lastBtnToggle = millis();
            centerPage = (centerPage + 1) % 2;
          } else if (!phonePressed) {
            phoneBtnPressed = false;
          }
        }
        break;

      case 0x230:
        if (len >= 3) {
          doorMask = buf[2] & 0x7F;
        }
        break;

      case 0x295: // Коліщатко яскравості підсвітки приборки (156 .. 171)
        if (len >= 4 && buf[3] >= 120) {
          dimmerRaw = buf[3];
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

      case 0x375:
        if (len >= 2 && buf[0] == 0x00 && buf[1] >= 10 && buf[1] <= 165) {
          float rawLiters = buf[1] / 2.7f;
          if (!fuelInitialized) {
            fuelLiters = rawLiters;
            fuelInitialized = true;
          } else {
            if (fabsf(rawLiters - fuelLiters) < 12.0f) {
              fuelLiters = fuelLiters * 0.96f + rawLiters * 0.04f;
            }
          }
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
    lastCanActivity = millis();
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
    tft.setTextDatum(MC_DATUM);
    tft.setFreeFont(&FreeSansBold9pt7b);
    tft.setTextColor(activeAmber, COL_BG);
    tft.drawString("km/h", 120, 196);
    tft.setTextDatum(TL_DATUM);
    prevSpeed = -999;
  } else {
    tft.setTextFont(1);
    tft.setTextSize(1);
    tft.setTextColor(activeAmber, COL_BG);
    tft.setTextDatum(TL_DATUM);
    tft.drawString("FUEL L", 16, 56);
    tft.setTextDatum(TR_DATUM);
    tft.drawString("USED L", 224, 56);
    tft.drawFastVLine(120, 56, 44, activeAmber);

    tft.setTextDatum(TL_DATUM);
    tft.drawString("AVG L/100", 16, 164);
    tft.setTextDatum(TR_DATUM);
    tft.drawString((vehicleSpeed == 0) ? "INST L/h  " : "INST L/100", 224, 164);
    tft.drawFastVLine(120, 164, 44, activeAmber);
    tft.setTextDatum(TL_DATUM);

    prevFuelX10 = -999;
    prevUsedX10 = -999;
    prevRange = -999;
    prevAvgConsX10 = -999;
    prevInstConsX10 = -999;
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
    drawThermometerIcon(8, 12, tempCol);
    sprintf(buf, "%d", coolantTemp);
    drawSmoothField(26, 6, 68, 32, buf, tempCol, ML_DATUM, 18);
  }

  if (forceRedraw || (int)lowBeamOn != prevLowBeam) {
    prevLowBeam = (int)lowBeamOn;
    drawLowBeamIcon(103, 12, lowBeamOn);
  }

  int voltX10 = (int)(batteryVolt * 10.0 + 0.5);
  if (forceRedraw || voltX10 != prevVoltX10) {
    prevVoltX10 = voltX10;
    uint16_t voltCol = (batteryVolt > 5.0 && (batteryVolt < 12.0 || batteryVolt > 15.2)) ? COL_RED : activeAmber;
    sprintf(buf, "%.1f", batteryVolt);
    drawSmoothField(138, 6, 70, 32, buf, voltCol, MR_DATUM, 18);
    drawBatteryIcon(212, 13, voltCol);
  }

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
      int fuelX10 = (int)(fuelLiters * 10.0 + 0.5);
      if (forceRedraw || fuelX10 != prevFuelX10) {
        prevFuelX10 = fuelX10;
        uint16_t fuelCol = (fuelLiters <= 7.0f) ? COL_RED : activeAmber;
        sprintf(buf, "%.1f", fuelLiters);
        drawSmoothField(16, 70, 96, 28, buf, fuelCol, ML_DATUM, 12);
      }

      int usedX10 = (int)(usedFuelLiters * 10.0 + 0.5);
      if (forceRedraw || usedX10 != prevUsedX10) {
        prevUsedX10 = usedX10;
        sprintf(buf, "%.1f", (float)usedFuelLiters);
        drawSmoothField(128, 70, 96, 28, buf, activeAmber, MR_DATUM, 12);
      }

      rangeKm = (int)((fuelLiters / avgConsumption) * 100.0f + 0.5f);
      if (forceRedraw || rangeKm != prevRange) {
        prevRange = rangeKm;
        sprintf(buf, "%d km", rangeKm);
        drawSmoothField(24, 114, 192, 36, buf, activeAmber, MC_DATUM, 18);
      }

      int avgX10 = (int)(avgConsumption * 10.0 + 0.5);
      if (forceRedraw || avgX10 != prevAvgConsX10) {
        prevAvgConsX10 = avgX10;
        sprintf(buf, "%.1f", avgConsumption);
        drawSmoothField(16, 178, 96, 28, buf, activeAmber, ML_DATUM, 12);
      }

      float showInst = (vehicleSpeed == 0) ? instConsLph : instConsL100;
      int instX10 = (int)(showInst * 10.0 + 0.5) + ((vehicleSpeed == 0) ? 1000 : 0);
      if (forceRedraw || instX10 != prevInstConsX10) {
        prevInstConsX10 = instX10;
        tft.setTextFont(1);
        tft.setTextSize(1);
        tft.setTextColor(activeAmber, COL_BG);
        tft.setTextDatum(TR_DATUM);
        tft.drawString((vehicleSpeed == 0) ? "INST L/h  " : "INST L/100", 224, 164);
        tft.setTextDatum(TL_DATUM);

        sprintf(buf, "%.1f", showInst);
        drawSmoothField(128, 178, 96, 28, buf, activeAmber, MR_DATUM, 12);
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
  if (!isSleeping) {
    ledcWrite(0, getTargetBacklight());
  }
  drawStaticLayout();
  updateValues(true);
}

// --- СИНХРОННЕ ЗАТУХАННЯ ТА СОН (ЯК ШТАТНЕ ВІКОНЦЕ ОДОМЕТРА ZAFIRA B) ---
void enterStandbySleep() {
  if (isSleeping) return;
  isSleeping = true;
  ignitionOn = false;
  prevIgnitionOn = false;

  if (odoDirty) {
    saveOdoToMemory();
  }

  int curBl = getTargetBacklight();
  for (int b = curBl; b >= 0; b -= 12) {
    ledcWrite(0, b);
    delay(15);
  }
  ledcWrite(0, 0);

  tft.fillScreen(COL_BG);
  tft.writecommand(0x28);
  delay(20);
  tft.writecommand(0x10);
  delay(50);
}

// --- ТИХЕ ПРОБУДЖЕННЯ БЕЗ ЗАСТАВКИ (ВІДКРИТТЯ ДВЕРЕЙ / ВСТАВЛЕНИЙ КЛЮЧ) ---
void wakeUpQuietly() {
  if (!isSleeping) return;
  isSleeping = false;
  idleClosedStart = 0;

  tft.writecommand(0x11);
  delay(120);
  tft.writecommand(0x29);
  tft.fillScreen(COL_BG);

  drawStaticLayout();
  updateValues(true);
  ledcWrite(0, getTargetBacklight());
}

void setup() {
  pinMode(BL_PIN, OUTPUT);
  digitalWrite(BL_PIN, LOW);

  Serial.begin(115200);
  pinMode(RESET_BTN_PIN, INPUT_PULLUP);

  prefs.begin("bc_opel", false);
  tripOdo = prefs.getFloat("tripOdo", 0.0f);
  exactTotalOdo = prefs.getDouble("totalOdo", (double)INITIAL_TOTAL_ODO);
  usedFuelLiters = prefs.getDouble("usedFuel", 0.0);
  avgConsumption = prefs.getFloat("avgCons", 7.8f);

  ledcSetup(0, 5000, 8);
  ledcAttachPin(BL_PIN, 0);
  ledcWrite(0, 0);

  tft.init();
  tft.setRotation(2);
  tft.fillScreen(COL_BG);
  delay(80);

  drawOpelSplash();

  drawStaticLayout();
  updateValues(true);

  if (LS_CAN.begin(MCP_ANY, CAN_33K3BPS, MCP_8MHZ) == CAN_OK) {
    LS_CAN.setMode(MCP_NORMAL);
    lsCanReady = true;
  }

  lastCanActivity = millis();
}

void loop() {
  uint8_t prevDoors = doorMask;
  bool wasKeyInserted = keyInserted;

  readLSCAN();
  checkHardwareResetButton();

  // 1. Умови пробудження зі сну: відкрили двері, вставили ключ, повернули запалювання або ввімкнули світло
  bool wakeTrigger = (doorMask != 0 && prevDoors == 0) ||
                     (keyInserted && !wasKeyInserted) ||
                     (ignitionOn && !prevIgnitionOn) ||
                     (lightsOn && !prevLightsOn);

  if (isSleeping && wakeTrigger) {
    wakeUpQuietly();
  }

  // 2. Поворот ключа в запалювання (OFF -> ON) -> запуск вітальної анімації OPEL ZAFIRA!
  if (!isSleeping && ignitionOn && !prevIgnitionOn) {
    drawOpelSplash();
    drawStaticLayout();
    updateValues(true);
  }
  prevIgnitionOn = ignitionOn;
  prevKeyInserted = keyInserted;

  // 3. Відкаліброване коліщатко яскравості (156 .. 171) -> плавна зміна яскравості
  if (!isSleeping && lightsOn && (dimmerRaw != prevDimmerRaw)) {
    prevDimmerRaw = dimmerRaw;
    ledcWrite(0, getTargetBacklight());
  }

  // 4. Синхронне засинання зі штатною приборкою:
  // Якщо ключ витягнуто (keyInserted == false) і всі двері зачинено (doorMask == 0) понад 6 секунд
  // АБО в шині повна тиша понад 15 секунд -> плавно гасимо екран!
  if (!isSleeping) {
    bool carIdleClosed = (!ignitionOn && !keyInserted && doorMask == 0 && !lightsOn);
    if (carIdleClosed) {
      if (idleClosedStart == 0) idleClosedStart = millis();
      if (millis() - idleClosedStart >= 6000) {
        enterStandbySleep();
      }
    } else {
      idleClosedStart = 0;
    }

    if (!isSleeping && (millis() - lastCanActivity >= CAN_SLEEP_TIMEOUT_MS)) {
      enterStandbySleep();
    }
  }

  if (isSleeping) {
    delay(20);
    return;
  }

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
    if (ignitionOn && (batteryVolt > 13.0f || vehicleSpeed > 0)) {
      usedFuelLiters += (instConsLph / 3600.0);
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
