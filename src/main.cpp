#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <mcp_can.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Update.h>

TFT_eSPI tft = TFT_eSPI();
TFT_eSprite numSpr = TFT_eSprite(&tft);
Preferences prefs;
WebServer otaServer(80);
DNSServer dnsServer;

const int LS_CS_PIN = 5;
const int HS_CS_PIN = 27;
const int BL_PIN = 32;
const int RESET_BTN_PIN = 26;

MCP_CAN LS_CAN(LS_CS_PIN);
MCP_CAN HS_CAN(HS_CS_PIN);
bool lsCanReady = false;
bool hsCanReady = false;
unsigned long lastHsCanPacket = 0;
unsigned long lastObdSpeedMs = 0;

const long INITIAL_TOTAL_ODO = 357928;
const float OIL_LIMIT_KM = 8000.0f;
const float OIL_LIMIT_HOURS = 250.0f;

#define COL_BG         0x0000
#define COL_AMBER      0xD260
#define COL_RED        0xF800
#define COL_YELLOW     0xFFE0
#define COL_WIFI_BLUE  0x3DDF
#define COL_GREEN_OK   0x07E0

int coolantTemp = 0;
float batteryVolt = 0.0;
int vehicleSpeed = 0;
int prevVehicleSpeed = 0;
double exactTotalOdo = 0.0;
long totalOdo = 0;
float tripOdo = 0.0;

float oilKm = 0.0f;
float oilHours = 0.0f;
bool oilResetBanner = false;
unsigned long oilResetMs = 0;
unsigned long oilDueBannerUntil = 0;

float fuelLiters = 20.0f;
bool fuelInitialized = false;
double usedFuelLiters = 0.0;
float instConsLph = 0.8f;
float instConsL100 = 7.8f;
float avgConsumption = 7.8f;
int rangeKm = 256;
int engRpm = 0;
int engMapKpa = 35;
int engIat = 10;
float engTiming = 0.0f;
float engStft = 0.0f;
float engLtft = 0.0f;

float wheelSpd[4] = {0, 0, 0, 0};
bool wheelDataValid = false;
float tpmsRefRatio[4] = {1.0f, 1.0f, 1.0f, 1.0f};
bool tpmsCalibrated = false;
int tpmsCalibSamples = 0;
float tpmsCalibAcc[4] = {0, 0, 0, 0};
int tpmsLowCounter[4] = {0, 0, 0, 0};
int flatTireIndex = -1;
int prevFlatTireIndex = -1;
bool tpmsAlertDismissed = false;

String dtcCodes[6];
int dtcCount = 0;
bool dtcClearedBanner = false;
unsigned long dtcClearedMs = 0;
unsigned long lastObdPoll = 0;
int obdPollStep = 0;

int centerPage = 0; // 0: Speed, 1: Fuel, 2: Engine Live, 3: DTC, 4: Oil Service
int prevCenterPage = -1;

bool phoneBtnPressed = false;
unsigned long phoneBtnDownMs = 0;
bool phoneLongHandled = false;

bool voiceBtnPressed = false;
unsigned long voiceBtnDownMs = 0;
bool voiceLongHandled = false;

bool wifiOtaActive = false;
int prevWifiOtaState = -1;

bool ignitionOn = false;
bool prevIgnitionOn = false;
bool canSynced = false;

bool lightsOn = false;
bool lowBeamOn = false;
bool prevLightsOn = false;
int prevLowBeam = -1;
uint8_t dimmerRaw = 165;
uint8_t prevDimmerRaw = 0xFF;

uint8_t doorMask = 0;
uint8_t prevDoorMask = 0xFF;

int prevCoolant = -999, prevVoltX10 = -999, prevSpeed = -999;
long prevTripX10 = -999, prevOdo = -999;
int prevFuelX10 = -999, prevUsedX10 = -999, prevRange = -999;
int prevAvgConsX10 = -999, prevInstConsX10 = -999;
int prevEngRpm = -999, prevEngMap = -999, prevEngIat = -999;
int prevEngTimX10 = -999, prevEngStftX10 = -999, prevEngLtftX10 = -999;
int prevDtcHash = -999;
long prevOilKm = -999;
int prevOilHrsX10 = -999;
bool prevOilBanner = false;

unsigned long lastDraw = 0, lastTripCalc = 0, lastTripSave = 0;
bool odoDirty = false;
unsigned long doorWakeUntil = 0;
bool isSleeping = false;
unsigned long hwBtnPressStart = 0;
bool hwBtnResetDone = false;
uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

int getTargetBacklight() {
  if (!lightsOn) return 255;
  int clamped = constrain((int)dimmerRaw, 156, 171);
  return map(clamped, 156, 171, 90, 230);
}

void drawCleanOpelLogo() {
  int cx = 120, cy = 132;
  uint16_t colWhite = 0xFFFF;
  for (int r = 44; r <= 48; r++) tft.drawCircle(cx, cy, r, colWhite);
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
  for (int i = 0; i < 6; i++) {
    char s[2] = { letters[i], '\0' };
    tft.drawString(s, (cx - 75) + i * 30, cy + 78);
  }
  tft.setTextDatum(TL_DATUM);
}

void drawOpelSplash() {
  tft.fillScreen(COL_BG);
  ledcWrite(0, 0);
  drawCleanOpelLogo();
  delay(40);
  int maxBl = getTargetBacklight();
  for (int step = 0; step <= 30; step++) { float k = (float)step / 30.0f; ledcWrite(0, (int)(maxBl * k * k)); delay(20); }
  delay(850);
  for (int step = 30; step >= 0; step--) { float k = (float)step / 30.0f; ledcWrite(0, (int)(maxBl * k * k)); delay(20); }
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
  uint16_t cGlow = rgb565(0, 48, 16), cMain = rgb565(0, 138, 45), cLight = rgb565(55, 175, 85);
  tft.fillCircle(x + 19, y + 11, 9, cGlow);
  tft.fillCircle(x + 19, y + 11, 8, cMain);
  tft.fillRect(x + 10, y + 2, 9, 19, COL_BG);
  tft.fillRoundRect(x + 16, y + 3, 3, 17, 1, cMain);
  tft.drawPixel(x + 22, y + 7, cLight); tft.drawPixel(x + 23, y + 8, cLight); tft.drawPixel(x + 23, y + 9, cLight);
  for (int i = 0; i < 4; i++) {
    int yR = y + 3 + i * 4, yL = yR + 3;
    tft.drawLine(x + 4, yL - 1, x + 13, yR, cMain); tft.drawLine(x + 4, yL, x + 13, yR + 1, cMain);
    tft.drawLine(x + 1, yL, x + 4, yL - 1, cGlow); tft.drawLine(x + 1, yL + 1, x + 4, yL, cGlow);
  }
}

void drawWifiIcon(int x, int y, bool active) {
  tft.fillRect(x - 10, y - 2, 20, 16, COL_BG);
  if (!active) return;
  tft.fillCircle(x, y + 11, 2, COL_WIFI_BLUE);
  tft.drawCircleHelper(x, y + 11, 5, 1, COL_WIFI_BLUE); tft.drawCircleHelper(x, y + 11, 5, 2, COL_WIFI_BLUE);
  tft.drawCircleHelper(x, y + 11, 8, 1, COL_WIFI_BLUE); tft.drawCircleHelper(x, y + 11, 8, 2, COL_WIFI_BLUE);
}
void qrPutFinder(uint8_t m[29][29], int r0, int c0) {
  for (int r = -1; r <= 7; r++) {
    for (int c = -1; c <= 7; c++) {
      int rr = r0 + r, cc = c0 + c;
      if (rr < 0 || rr >= 29 || cc < 0 || cc >= 29) continue;
      bool dark = (r >= 0 && r <= 6 && c >= 0 && c <= 6) && (r == 0 || r == 6 || c == 0 || c == 6 || (r >= 2 && r <= 4 && c >= 2 && c <= 4));
      m[rr][cc] = dark ? 3 : 2;
    }
  }
}

void qrPutAlign(uint8_t m[29][29], int r0, int c0) {
  for (int r = -2; r <= 2; r++)
    for (int c = -2; c <= 2; c++)
      m[r0 + r][c0 + c] = (abs(r) == 2 || abs(c) == 2 || (r == 0 && c == 0)) ? 3 : 2;
}

uint8_t gfMul(uint8_t a, uint8_t b) {
  uint8_t res = 0;
  while (b) { if (b & 1) res ^= a; a = (a << 1) ^ ((a & 0x80) ? 0x1D : 0); b >>= 1; }
  return res;
}

void drawWifiQrScreen() {
  tft.fillRect(16, 52, 208, 166, COL_BG);
  const char* payload = "WIFI:T:WPA;S:OPEL_ZAFIRA_BC;P:12345678;;";
  int len = strlen(payload);
  uint8_t codewords[70] = {0};
  int bitPos = 0;
  auto pushBits = [&](uint32_t val, int bits) {
    for (int i = bits - 1; i >= 0; i--) { if ((val >> i) & 1) codewords[bitPos >> 3] |= (1 << (7 - (bitPos & 7))); bitPos++; }
  };
  pushBits(0b0100, 4); pushBits(len, 8);
  for (int i = 0; i < len; i++) pushBits((uint8_t)payload[i], 8);
  pushBits(0, 4); while (bitPos & 7) bitPos++;
  uint8_t pads[2] = {0xEC, 0x11}; int pIdx = 0;
  while ((bitPos >> 3) < 55) { codewords[bitPos >> 3] = pads[pIdx & 1]; bitPos += 8; pIdx++; }

  uint8_t gen[16] = {1, 0}, alpha = 1;
  for (int i = 0; i < 15; i++) {
    for (int j = i + 1; j > 0; j--) gen[j] = gen[j - 1] ^ gfMul(gen[j], alpha);
    gen[0] = gfMul(gen[0], alpha); alpha = gfMul(alpha, 2);
  }
  uint8_t ecc[15] = {0};
  for (int i = 0; i < 55; i++) {
    uint8_t factor = codewords[i] ^ ecc[0]; memmove(ecc, ecc + 1, 14); ecc[14] = 0;
    for (int j = 0; j < 15; j++) ecc[j] ^= gfMul(gen[14 - j], factor);
  }
  memcpy(codewords + 55, ecc, 15);

  uint8_t m[29][29] = {{0}};
  qrPutFinder(m, 0, 0); qrPutFinder(m, 0, 22); qrPutFinder(m, 22, 0); qrPutAlign(m, 22, 22);
  for (int i = 8; i <= 20; i++) { m[6][i] = (i % 2 == 0) ? 3 : 2; m[i][6] = (i % 2 == 0) ? 3 : 2; }
  m[21][8] = 3;
  for (int i = 0; i < 9; i++) { if (m[8][i] == 0) m[8][i] = 2; if (m[i][8] == 0) m[i][8] = 2; }
  for (int i = 0; i < 8; i++) { if (m[8][21 + i] == 0) m[8][21 + i] = 2; if (m[21 + i][8] == 0) m[21 + i][8] = 2; }

  int totalBits = 70 * 8, bIdx = 0, dir = -1;
  for (int col = 28; col > 0; col -= 2) {
    if (col == 6) col--;
    for (int step = 0; step < 29; step++) {
      int r = (dir == -1) ? (28 - step) : step;
      for (int dx = 0; dx < 2; dx++) {
        int c = col - dx;
        if (m[r][c] == 0) {
          bool bit = (bIdx < totalBits) ? ((codewords[bIdx >> 3] >> (7 - (bIdx & 7))) & 1) : false;
          if (bIdx < totalBits) bIdx++;
          if ((r + c) % 2 == 0) bit = !bit;
          m[r][c] = bit ? 1 : 0;
        }
      }
    }
    dir = -dir;
  }

  uint16_t fmt = 0x77C4;
  int fCoords1[15][2] = {{8,0},{8,1},{8,2},{8,3},{8,4},{8,5},{8,7},{8,8},{7,8},{5,8},{4,8},{3,8},{2,8},{1,8},{0,8}};
  int fCoords2[15][2] = {{28,8},{27,8},{26,8},{25,8},{24,8},{23,8},{22,8},{8,21},{8,22},{8,23},{8,24},{8,25},{8,26},{8,27},{8,28}};
  for (int i = 0; i < 15; i++) {
    uint8_t v = ((fmt >> (14 - i)) & 1) ? 3 : 2;
    m[fCoords1[i][0]][fCoords1[i][1]] = v; m[fCoords2[i][0]][fCoords2[i][1]] = v;
  }

  int scale = 4, pad = 6, boxSize = 29 * scale + pad * 2, x0 = (240 - boxSize) / 2, y0 = 56;
  tft.fillRoundRect(x0, y0, boxSize, boxSize, 4, 0xFFFF);
  for (int r = 0; r < 29; r++)
    for (int c = 0; c < 29; c++)
      if (m[r][c] & 1) tft.fillRect(x0 + pad + c * scale, y0 + pad + r * scale, scale, scale, 0x0000);

  tft.setTextFont(1); tft.setTextSize(1); tft.setTextDatum(MC_DATUM);
  tft.setTextColor(COL_WIFI_BLUE, COL_BG); tft.drawString("WI-FI: OPEL_ZAFIRA_BC", 120, 194);
  tft.setTextColor(COL_AMBER, COL_BG); tft.drawString("192.168.4.1", 120, 207);
  tft.setTextDatum(TL_DATUM);
}
void drawGradientLine(int yBase) {
  for (int x = 10; x <= 230; x++) {
    float dist = (float)abs(x - 120) / 110.0f;
    uint16_t col = ((uint8_t)(31.0 * (1.0 - 0.84 * dist * dist)) << 11);
    for (int t = 0; t < 5; t++) {
      if ((x == 10 || x == 230) && (t == 0 || t == 4)) continue;
      tft.drawPixel(x, yBase + t, col);
    }
  }
}

void drawCarDoors(uint8_t mask, int flatWheel = -1) {
  tft.fillRect(16, 52, 208, 166, COL_BG);
  int cx = 120, y0 = 56;
  for (int dy = 0; dy <= 148; dy++) {
    float halfW = (dy < 26) ? (26.5f * sqrtf(1.0f - powf(1.0f - dy / 26.0f, 2) * 0.85f))
                : (dy <= 132) ? (26.5f + (dy - 26) / 106.0f)
                : (27.5f * sqrtf(fmaxf(0.0f, 1.0f - powf((dy - 132) / 16.0f, 2) * 0.78f)));
    int wInt = (int)(halfW + 0.5f), y = y0 + dy;
    for (int dx = -wInt; dx <= wInt; dx++) {
      float nx = (wInt > 0) ? ((float)abs(dx) / halfW) : 0.0f, shade = 1.0f - 0.40f * nx * nx;
      uint8_t r = 162 * shade, g = 172 * shade, b = 184 * shade;
      if (dy >= 1 && dy <= 3 && abs(dx) <= 13) { r = 225; g = 230; b = 235; }
      if (dy >= 1 && dy <= 4 && abs(dx) <= 2)  { r = 245; g = 248; b = 252; }
      if (dy >= 5 && dy <= 18 && nx > 0.66f && nx < 0.94f) { r = 242; g = 245; b = 250; }
      float gTop = 29.0f + 4.5f * (nx * nx * 2.2f), gBot = 56.0f - 2.0f * (nx * nx * 2.0f), gW = 21.5f - (dy - 29) * 0.09f;
      if (dy >= (int)gTop && dy <= (int)gBot && abs(dx) <= (int)gW) { r = 14; g = 16; b = 20; if (dy >= 31 && dy <= 33 && abs(dx) <= 14) { r = 42; g = 46; b = 52; } }
      float rW = 19.0f - ((float)(dy - 56) / 75.0f) * 3.5f;
      if (dy >= 56 && dy <= 131 && abs(dx) <= (int)rW) { if (abs(dx) >= (int)rW - 1) { r = 82; g = 92; b = 104; } else { r = 172; g = 180; b = 190; } }
      if (dy >= 45 && dy <= 131 && abs(dx) >= (int)(rW + 1) && abs(dx) <= (int)(halfW - 2) && !((dy >= 76 && dy <= 78) || (dy >= 107 && dy <= 109))) { r = 14; g = 16; b = 20; }
      if (dy >= 132 && dy <= 133 && abs(dx) <= 6) { r = 230; g = 25; b = 25; }
      if (dy >= 134 && dy <= 143 && abs(dx) <= (int)(16.0f + (dy - 134) * 0.45f)) { r = 14; g = 16; b = 20; }
      if (dy >= 138 && dy <= 145 && nx > 0.72f) { r = 215; g = 22; b = 22; }
      tft.drawPixel(cx + dx, y, rgb565(r, g, b));
    }
  }
  tft.drawFastVLine(cx, y0 + 126, 5, rgb565(16, 18, 22));
  uint16_t cMir = rgb565(132, 142, 154), cMirD = rgb565(82, 92, 104);
  tft.drawLine(cx - 26, y0 + 42, cx - 32, y0 + 43, cMirD); tft.fillTriangle(cx - 30, y0 + 42, cx - 38, y0 + 44, cx - 37, y0 + 46, cMir);
  tft.drawLine(cx + 26, y0 + 42, cx + 32, y0 + 43, cMirD); tft.fillTriangle(cx + 30, y0 + 42, cx + 38, y0 + 44, cx + 37, y0 + 46, cMir);

  if (mask & 0x40) { tft.fillRect(cx - 29, y0 + 48, 5, 30, COL_BG); for (int w = 0; w < 4; w++) tft.drawLine(cx - 27, y0 + 48 + w, cx - 60, y0 + 72 + w, COL_RED); tft.drawLine(cx - 60, y0 + 72, cx - 60, y0 + 76, COL_RED); }
  if (mask & 0x10) { tft.fillRect(cx + 25, y0 + 48, 5, 30, COL_BG); for (int w = 0; w < 4; w++) tft.drawLine(cx + 27, y0 + 48 + w, cx + 60, y0 + 72 + w, COL_RED); tft.drawLine(cx + 60, y0 + 72, cx + 60, y0 + 76, COL_RED); }
  if (mask & 0x20) { tft.fillRect(cx - 29, y0 + 80, 5, 29, COL_BG); for (int w = 0; w < 4; w++) tft.drawLine(cx - 27, y0 + 80 + w, cx - 58, y0 + 104 + w, COL_RED); tft.drawLine(cx - 58, y0 + 104, cx - 58, y0 + 108, COL_RED); }
  if (mask & 0x0B) { tft.fillRect(cx + 25, y0 + 80, 5, 29, COL_BG); for (int w = 0; w < 4; w++) tft.drawLine(cx + 27, y0 + 80 + w, cx + 58, y0 + 104 + w, COL_RED); tft.drawLine(cx + 58, y0 + 104, cx + 58, y0 + 108, COL_RED); }
  if (mask & 0x04) { tft.fillRect(cx - 20, y0 + 144, 40, 5, COL_BG); for (int w = 0; w < 3; w++) { tft.drawLine(cx - 18, y0 + 133 + w, cx - 23, y0 + 154 + w, COL_RED); tft.drawLine(cx + 18, y0 + 133 + w, cx + 23, y0 + 154 + w, COL_RED); tft.drawLine(cx - 23, y0 + 154 + w, cx + 23, y0 + 154 + w, COL_RED); } }

  if (flatWheel >= 0 && flatWheel <= 3) {
    int wx = (flatWheel == 0 || flatWheel == 2) ? (cx - 35) : (cx + 27);
    int wy = (flatWheel == 0 || flatWheel == 1) ? (y0 + 20) : (y0 + 106);
    tft.fillRoundRect(wx, wy, 8, 24, 2, COL_RED);
    tft.drawRoundRect(wx - 1, wy - 1, 10, 26, 3, COL_YELLOW);
    int ty = y0 + 78;
    tft.fillTriangle(cx, ty, cx - 14, ty + 24, cx + 14, ty + 24, COL_YELLOW);
    tft.drawTriangle(cx, ty, cx - 14, ty + 24, cx + 14, ty + 24, COL_RED);
    tft.fillRect(cx - 1, ty + 8, 3, 9, COL_BG);
    tft.fillRect(cx - 1, ty + 19, 3, 3, COL_BG);
  }
}

void saveOdoToMemory() {
  prefs.putFloat("tripOdo", tripOdo);
  prefs.putDouble("totalOdo", exactTotalOdo);
  prefs.putDouble("usedFuel", usedFuelLiters);
  prefs.putFloat("avgCons", avgConsumption);
  prefs.putFloat("oilKm", oilKm);
  prefs.putFloat("oilHrs", oilHours);
  odoDirty = false;
  lastTripSave = millis();
}

void resetTripCounter() {
  tripOdo = 0.0f; usedFuelLiters = 0.0; avgConsumption = 7.8f;
  prevTripX10 = -999; prevUsedX10 = -999; prevAvgConsX10 = -999;
  saveOdoToMemory();
}

void resetOilService() {
  oilKm = 0.0f;
  oilHours = 0.0f;
  oilResetBanner = true;
  oilResetMs = millis();
  prevOilKm = -999;
  prevOilHrsX10 = -999;
  saveOdoToMemory();
}
String getOtaPageHtml() {
  String html = F("<!DOCTYPE html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>");
  html += F("<title>OPEL ZAFIRA BC OTA</title>");
  html += F("<style>body{background:#111;color:#f59e0b;font-family:sans-serif;text-align:center;padding:24px;}");
  html += F("h2{color:#fff;margin-bottom:8px;}p{color:#ccc;font-size:15px;}input[type=file]{margin:22px 0;color:#fff;font-size:16px;}");
  html += F("button{background:#f59e0b;color:#000;border:none;padding:15px 30px;font-size:18px;font-weight:bold;border-radius:8px;cursor:pointer;}");
  html += F("</style></head><body><h2>OPEL ZAFIRA BC</h2><p>Select firmware.bin:</p>");
  html += F("<form method='POST' action='/update' enctype='multipart/form-data'>");
  html += F("<input type='file' name='update' accept='.bin' required><br>");
  html += F("<button type='submit'>UPDATE FIRMWARE</button></form></body></html>");
  return html;
}

void handleOtaRoot() { otaServer.send(200, "text/html", getOtaPageHtml()); }
void handleOtaNotFound() { otaServer.sendHeader("Location", "http://192.168.4", true); otaServer.send(302, "text/plain", ""); }
void handleOtaDone() { otaServer.sendHeader("Connection", "close"); otaServer.send(200, "text/plain", Update.hasError() ? "ERROR" : "OK! Rebooting..."); delay(600); ESP.restart(); }
void handleOtaUpload() {
  HTTPUpload& upload = otaServer.upload();
  if (upload.status == UPLOAD_FILE_START) Update.begin(UPDATE_SIZE_UNKNOWN);
  else if (upload.status == UPLOAD_FILE_WRITE) Update.write(upload.buf, upload.currentSize);
  else if (upload.status == UPLOAD_FILE_END) Update.end(true);
}

void startWifiOta() {
  if (wifiOtaActive) return;
  wifiOtaActive = true;
  if (odoDirty) saveOdoToMemory();
  WiFi.mode(WIFI_AP);
  IPAddress apIP(192, 168, 4, 1);
  WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));
  WiFi.softAP("OPEL_ZAFIRA_BC", "12345678");
  dnsServer.start(53, "*", apIP);
  otaServer.on("/", HTTP_GET, handleOtaRoot);
  otaServer.onNotFound(handleOtaNotFound);
  otaServer.on("/update", HTTP_POST, handleOtaDone, handleOtaUpload);
  otaServer.begin();
}

void stopWifiOta() {
  if (!wifiOtaActive) return;
  wifiOtaActive = false; dnsServer.stop(); otaServer.stop(); WiFi.softAPdisconnect(true); WiFi.mode(WIFI_OFF);
}

void toggleWifiOta() { if (wifiOtaActive) stopWifiOta(); else startWifiOta(); }

String decodeDtc(uint8_t hi, uint8_t lo) {
  const char chType[4] = { 'P', 'C', 'B', 'U' };
  char buf[8];
  snprintf(buf, sizeof(buf), "%c%d%01X%02X", chType[(hi >> 6) & 0x03], (hi >> 4) & 0x03, hi & 0x0F, lo);
  return String(buf);
}

void sendObdReq(uint8_t mode, uint8_t pid) {
  if (!hsCanReady) return;
  byte txBuf[8] = { (mode == 0x03 || mode == 0x04) ? (byte)0x01 : (byte)0x02, mode, pid, 0, 0, 0, 0, 0 };
  HS_CAN.sendMsgBuf(0x7DF, 0, 8, txBuf);
}

void clearEngineDtc() {
  if (!hsCanReady) return;
  sendObdReq(0x04, 0x00);
  dtcCount = 0;
  dtcClearedBanner = true;
  dtcClearedMs = millis();
  prevDtcHash = -999;
}

void processTpmsWheels() {
  if (!wheelDataValid) return;
  float avgSpd = (wheelSpd[0] + wheelSpd[1] + wheelSpd[2] + wheelSpd[3]) * 0.25f;
  if (avgSpd < 35.0f || avgSpd > 140.0f) return;

  float leftAvg = (wheelSpd[0] + wheelSpd[2]) * 0.5f;
  float rightAvg = (wheelSpd[1] + wheelSpd[3]) * 0.5f;
  if (fabsf(leftAvg - rightAvg) / avgSpd > 0.022f) return;

  if (!tpmsCalibrated) {
    for (int i = 0; i < 4; i++) tpmsCalibAcc[i] += (wheelSpd[i] / avgSpd);
    tpmsCalibSamples++;
    if (tpmsCalibSamples >= 60) {
      for (int i = 0; i < 4; i++) {
        tpmsRefRatio[i] = tpmsCalibAcc[i] / 60.0f;
        char k[8]; sprintf(k, "tRef%d", i);
        prefs.putFloat(k, tpmsRefRatio[i]);
      }
      tpmsCalibrated = true;
      prefs.putBool("tpmsCal", true);
    }
    return;
  }

  for (int i = 0; i < 4; i++) {
    float curRatio = wheelSpd[i] / avgSpd;
    if (curRatio > tpmsRefRatio[i] * 1.008f) {
      tpmsLowCounter[i]++;
      if (tpmsLowCounter[i] >= 50) flatTireIndex = i;
    } else if (tpmsLowCounter[i] > 0) {
      tpmsLowCounter[i]--;
    }
  }
}

void updateFuelCalcFromEngine() {
  if (engRpm < 300) { instConsLph = 0.0f; return; }
  float tempK = (float)engIat + 273.15f;
  if (tempK < 230.0f) tempK = 283.15f;

  // Динамічне наповнення циліндрів VE (0.53 на ХХ до 0.85 під навантаженням) + корекції STFT/LTFT
  float ve = 0.53f + constrain(((float)engMapKpa - 36.0f) / 60.0f, 0.0f, 1.0f) * 0.32f;
  float trimFactor = 1.0f + constrain((engStft + engLtft) / 100.0f, -0.25f, 0.25f);

  float imap = ((float)engRpm * (float)engMapKpa) / (tempK * 2.0f);
  float mafGps = (imap / 60.0f) * ve * 1.598f * 28.97f / 8.314f;
  float fuelLph = ((mafGps / 14.7f) * 3600.0f / 750.0f) * trimFactor;
  if (fuelLph < 0.4f) fuelLph = 0.5f;
  if (fuelLph > 35.0f) fuelLph = 35.0f;
  instConsLph = instConsLph * 0.7f + fuelLph * 0.3f;

  if (vehicleSpeed >= 5) {
    float curL100 = (instConsLph / (float)vehicleSpeed) * 100.0f;
    if (curL100 > 50.0f) curL100 = 50.0f;
    instConsL100 = instConsL100 * 0.75f + curL100 * 0.25f;
    avgConsumption = avgConsumption * 0.996f + curL100 * 0.004f;
  }
}
void readHSCAN() {
  if (!hsCanReady) return;
  long unsigned int rxId;
  unsigned char len = 0, buf[8];

  while (HS_CAN.checkReceive() == CAN_MSGAVAIL) {
    HS_CAN.readMsgBuf(&rxId, &len, buf);
    uint32_t id = rxId & 0x1FFFFFFF;
    lastHsCanPacket = millis();

    if (id == 0x110 && len >= 8) {
      wheelSpd[0] = (((uint16_t)(buf[0] & 0x3F) << 8) | buf[1]) * 0.01f;
      wheelSpd[1] = (((uint16_t)(buf[2] & 0x3F) << 8) | buf[3]) * 0.01f;
      wheelSpd[2] = (((uint16_t)(buf[4] & 0x3F) << 8) | buf[5]) * 0.01f;
      wheelSpd[3] = (((uint16_t)(buf[6] & 0x3F) << 8) | buf[7]) * 0.01f;
      wheelDataValid = true;
      processTpmsWheels();
    } else if (id == 0x7E8 && len >= 4) {
      if (buf[1] == 0x41) {
        uint8_t pid = buf[2];
        if (pid == 0x0C && len >= 5) { engRpm = (((int)buf[3] << 8) | buf[4]) / 4; updateFuelCalcFromEngine(); }
        else if (pid == 0x0D && len >= 4) { vehicleSpeed = buf[3]; lastObdSpeedMs = millis(); }
        else if (pid == 0x0B && len >= 4) engMapKpa = buf[3];
        else if (pid == 0x0F && len >= 4) engIat = (int)buf[3] - 40;
        else if (pid == 0x0E && len >= 4) engTiming = (buf[3] / 2.0f) - 64.0f;
        else if (pid == 0x06 && len >= 4) engStft = ((int)buf[3] - 128) * 100.0f / 128.0f;
        else if (pid == 0x07 && len >= 4) engLtft = ((int)buf[3] - 128) * 100.0f / 128.0f;
      } else if (buf[1] == 0x43 && len >= 3) {
        int num = buf[2];
        dtcCount = 0;
        for (int i = 0; i < num && (3 + i * 2 + 1) < len && dtcCount < 6; i++) {
          uint8_t hi = buf[3 + i * 2], lo = buf[4 + i * 2];
          if (hi != 0 || lo != 0) dtcCodes[dtcCount++] = decodeDtc(hi, lo);
        }
      }
    }
  }

  if (ignitionOn && !wifiOtaActive && doorMask == 0 && (millis() - lastObdPoll >= 130)) {
    lastObdPoll = millis();
    if (centerPage == 2) {
      const uint8_t pids[6] = { 0x0C, 0x0B, 0x0F, 0x0E, 0x06, 0x07 };
      sendObdReq(0x01, pids[obdPollStep % 6]);
    } else if (centerPage == 3 && !dtcClearedBanner) {
      if (obdPollStep % 8 == 0) sendObdReq(0x03, 0x00);
      else sendObdReq(0x01, (obdPollStep % 2 == 0) ? 0x0C : 0x0D);
    } else {
      const uint8_t bgPids[6] = { 0x0D, 0x0C, 0x0B, 0x0F, 0x06, 0x07 };
      sendObdReq(0x01, bgPids[obdPollStep % 6]);
    }
    obdPollStep++;
  }
}

void readLSCAN() {
  if (!lsCanReady) return;
  long unsigned int rxId;
  unsigned char len = 0, buf[8];
  while (LS_CAN.checkReceive() == CAN_MSGAVAIL) {
    LS_CAN.readMsgBuf(&rxId, &len, buf);
    uint32_t id = rxId & 0x1FFFFFFF;
    switch (id) {
      case 0x108:
        if (len >= 6 && (millis() - lastObdSpeedMs > 1000)) {
          uint16_t rawSpd = ((uint16_t)buf[4] << 8) | buf[5];
          vehicleSpeed = rawSpd / 128;
        }
        break;
      case 0x145:
        if (len >= 4) { int t = (int)buf[3] - 40; if (t > -30 && t < 150) coolantTemp = t; }
        break;
      case 0x170:
        if (len >= 1) { ignitionOn = ((buf[0] & 0x04) != 0); canSynced = true; }
        break;
      case 0x175:
        if (len >= 6) {
          // Кнопка ТРУБКА (вперед / OTA)
          bool phonePressed = ((buf[5] & 0x40) != 0);
          if (phonePressed) {
            if (!phoneBtnPressed) { phoneBtnPressed = true; phoneBtnDownMs = millis(); phoneLongHandled = false; }
            else if (!phoneLongHandled && (millis() - phoneBtnDownMs >= 5000)) { phoneLongHandled = true; toggleWifiOta(); }
          } else if (phoneBtnPressed) {
            if (!phoneLongHandled && (millis() - phoneBtnDownMs >= 50) && !wifiOtaActive) {
              if (flatTireIndex >= 0 && !tpmsAlertDismissed) tpmsAlertDismissed = true;
              else {
                centerPage = (centerPage + 1) % 5;
                if (centerPage == 3) { dtcClearedBanner = false; prevDtcHash = -999; sendObdReq(0x03, 0x00); }
              }
            }
            phoneBtnPressed = false;
          }

          // Верхня кнопка ГУЧНОМОВЕЦЬ над трубкою (назад / скидання DTC або OIL)
          bool voicePressed = ((buf[5] & 0x20) != 0);
          if (voicePressed) {
            if (!voiceBtnPressed) { voiceBtnPressed = true; voiceBtnDownMs = millis(); voiceLongHandled = false; }
            else if (!voiceLongHandled && (millis() - voiceBtnDownMs >= 3000) && !wifiOtaActive) {
              voiceLongHandled = true;
              if (centerPage == 3) clearEngineDtc();
              else if (centerPage == 4) resetOilService();
            }
          } else if (voiceBtnPressed) {
            if (!voiceLongHandled && (millis() - voiceBtnDownMs >= 50) && !wifiOtaActive) {
              if (flatTireIndex >= 0 && !tpmsAlertDismissed) tpmsAlertDismissed = true;
              else {
                centerPage = (centerPage + 4) % 5;
                if (centerPage == 3) { dtcClearedBanner = false; prevDtcHash = -999; sendObdReq(0x03, 0x00); }
              }
            }
            voiceBtnPressed = false;
          }
        }
        break;
      case 0x230:
        if (len >= 3) { doorMask = buf[2] & 0x7F; canSynced = true; }
        break;
      case 0x295:
        if (len >= 4) dimmerRaw = buf[3];
        break;
      case 0x305:
        if (len >= 3) { lightsOn = ((buf[2] & 0xE0) != 0); lowBeamOn = ((buf[2] & 0x80) != 0); canSynced = true; }
        break;
      case 0x375:
        if (len >= 2 && buf[0] == 0x00 && buf[1] >= 25 && buf[1] <= 220) {
          float rawLiters = constrain(58.0f - ((float)buf[1] - 32.0f) * 0.32f, 0.0f, 58.0f);
          if (!fuelInitialized) { fuelLiters = rawLiters; fuelInitialized = true; }
          else if (fabsf(rawLiters - fuelLiters) < 12.0f) fuelLiters = fuelLiters * 0.96f + rawLiters * 0.04f;
        }
        break;
      case 0x500:
        if (len >= 2 && buf[1] > 60 && buf[1] < 140) batteryVolt = buf[1] * 0.128f;
        break;
    }
  }
}

void checkHardwareResetButton() {
  // Фізична кнопка GPIO 26 відповідає ВИКЛЮЧНО за скидання добового пробігу (TRIP)
  if (digitalRead(RESET_BTN_PIN) == LOW) {
    doorWakeUntil = millis() + 4000;
    if (hwBtnPressStart == 0) { hwBtnPressStart = millis(); hwBtnResetDone = false; }
    else if (!hwBtnResetDone && (millis() - hwBtnPressStart >= 1500)) {
      hwBtnResetDone = true;
      resetTripCounter();
    }
  } else { hwBtnPressStart = 0; hwBtnResetDone = false; }
}
const uint8_t OPC_DIGIT_MAP[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };

uint16_t getTempGradientColor(int t) {
  if (t <= 35) return rgb565(30, 140, 255);
  if (t < 60) {
    float k = (float)(t - 35) / 25.0f;
    uint8_t r = (uint8_t)(30 + k * (210 - 30));
    uint8_t g = (uint8_t)(140 + k * (76 - 140));
    uint8_t b = (uint8_t)(255 + k * (0 - 255));
    return rgb565(r, g, b);
  }
  if (t <= 95) return COL_AMBER;
  if (t < 105) {
    float k = (float)(t - 95) / 10.0f;
    uint8_t r = (uint8_t)(210 + k * (255 - 210));
    uint8_t g = (uint8_t)(76 + k * (0 - 76));
    return rgb565(r, g, 0);
  }
  return COL_RED;
}

void drawBevelHSeg(TFT_eSprite& spr, int x, int y, int len, int th, uint16_t col) {
  int half = th / 2;
  for (int row = 0; row < th; row++) {
    int inset = abs(row - half), w = len - 2 * inset;
    if (w > 0) spr.drawFastHLine(x + inset, y + row, w, col);
  }
}

void drawBevelVSeg(TFT_eSprite& spr, int x, int y, int len, int th, uint16_t col) {
  int half = th / 2;
  for (int colIdx = 0; colIdx < th; colIdx++) {
    int inset = abs(colIdx - half), h = len - 2 * inset;
    if (h > 0) spr.drawFastVLine(x + colIdx, y + inset, h, col);
  }
}

void drawOpcGlyph(TFT_eSprite& spr, char ch, int x, int y, int gw, int gh, int th, uint16_t col) {
  if (ch == '.') { spr.fillRect(x, y + gh - th, th, th, col); return; }
  if (ch == '-') { drawBevelHSeg(spr, x + 2, y + (gh - th) / 2, gw - 4, th, col); return; }
  if (ch == 'k') {
    int midY = y + gh / 2; spr.fillRect(x, y + 3, th, gh - 3, col);
    for (int i = 0; i < th; i++) { spr.drawLine(x + th, midY - 1 + i, x + gw - 1, y + 5 + i, col); spr.drawLine(x + th, midY - 1 + i, x + gw - 1, y + gh - th + i, col); }
    return;
  }
  if (ch == 'm') {
    int topY = y + gh / 3, h = gh - gh / 3;
    spr.fillRect(x, topY, th, h, col); spr.fillRect(x + (gw - th) / 2, topY + 2, th, h - 2, col);
    spr.fillRect(x + gw - th, topY + 2, th, h - 2, col); spr.fillRect(x, topY, gw - 1, th, col);
    return;
  }
  if (ch == 'h') {
    spr.fillRect(x, y + 2, th, gh - 2, col);
    spr.fillRect(x, y + gh / 2, gw - 2, th, col);
    spr.fillRect(x + gw - th, y + gh / 2, th, gh / 2, col);
    return;
  }
  if (ch < '0' || ch > '9') return;
  uint8_t mask = OPC_DIGIT_MAP[ch - '0'];
  int midY = y + (gh / 2) - th / 2, vLenTop = midY - y - 1, vLenBot = (y + gh - th) - midY - 1;
  if (mask & 0x01) drawBevelHSeg(spr, x + 1, y, gw - 2, th, col);
  if (mask & 0x02) drawBevelVSeg(spr, x + gw - th, y + 1, vLenTop, th, col);
  if (mask & 0x04) drawBevelVSeg(spr, x + gw - th, midY + 1, vLenBot, th, col);
  if (mask & 0x08) drawBevelHSeg(spr, x + 1, y + gh - th, gw - 2, th, col);
  if (mask & 0x10) drawBevelVSeg(spr, x, midY + 1, vLenBot, th, col);
  if (mask & 0x20) drawBevelVSeg(spr, x, y + 1, vLenTop, th, col);
  if (mask & 0x40) drawBevelHSeg(spr, x + 2, midY, gw - 4, th, col);
}

void drawSmoothField(int x, int y, int w, int h, const char* text, uint16_t color, uint8_t datum, int fontSize) {
  numSpr.createSprite(w, h); numSpr.fillSprite(COL_BG);
  int gw = (fontSize == 8) ? 42 : ((fontSize == 18) ? 16 : ((fontSize == 9) ? 10 : 13));
  int gh = (fontSize == 8) ? 74 : ((fontSize == 18) ? 26 : ((fontSize == 9) ? 16 : 21));
  int th = (fontSize == 8) ? 9 : ((fontSize == 18) ? 4 : ((fontSize == 9) ? 2 : 3));
  int gap = (fontSize == 8) ? 8 : ((fontSize == 18) ? 4 : 3);
  int len = strlen(text), totalW = 0;
  for (int i = 0; i < len; i++) { char c = text[i]; totalW += ((c == '.') ? (th + 1) : ((c == ' ') ? (gw / 2) : gw)) + ((i < len - 1) ? gap : 0); }
  int curX = (datum == MC_DATUM) ? ((w - totalW) / 2) : ((datum == MR_DATUM) ? (w - totalW) : 0), curY = (h - gh) / 2;
  for (int i = 0; i < len; i++) {
    char c = text[i]; int cw = (c == '.') ? (th + 1) : ((c == ' ') ? (gw / 2) : gw);
    if (c != ' ') drawOpcGlyph(numSpr, c, curX, curY, cw, gh, th, color);
    curX += cw + gap;
  }
  numSpr.pushSprite(x, y); numSpr.deleteSprite();
}

void updateEngineLiveValues(bool forceRedraw) {
  char buf[24];
  if (forceRedraw || engRpm != prevEngRpm) { prevEngRpm = engRpm; sprintf(buf, "%d", engRpm); drawSmoothField(16, 68, 96, 26, buf, COL_AMBER, ML_DATUM, 12); }
  if (forceRedraw || engMapKpa != prevEngMap) { prevEngMap = engMapKpa; sprintf(buf, "%d", engMapKpa); drawSmoothField(128, 68, 96, 26, buf, COL_AMBER, MR_DATUM, 12); }
  if (forceRedraw || engIat != prevEngIat) { prevEngIat = engIat; sprintf(buf, "%d", engIat); drawSmoothField(16, 124, 96, 26, buf, COL_AMBER, ML_DATUM, 12); }
  int timX10 = (int)(engTiming * 10.0f + (engTiming >= 0 ? 0.5f : -0.5f));
  if (forceRedraw || timX10 != prevEngTimX10) { prevEngTimX10 = timX10; sprintf(buf, "%.1f", engTiming); drawSmoothField(128, 124, 96, 26, buf, COL_AMBER, MR_DATUM, 12); }
  int stftX10 = (int)(engStft * 10.0f + (engStft >= 0 ? 0.5f : -0.5f));
  if (forceRedraw || stftX10 != prevEngStftX10) { prevEngStftX10 = stftX10; sprintf(buf, "%.1f", engStft); drawSmoothField(16, 180, 96, 26, buf, (fabsf(engStft) > 15.0f) ? COL_RED : COL_AMBER, ML_DATUM, 12); }
  int ltftX10 = (int)(engLtft * 10.0f + (engLtft >= 0 ? 0.5f : -0.5f));
  if (forceRedraw || ltftX10 != prevEngLtftX10) { prevEngLtftX10 = ltftX10; sprintf(buf, "%.1f", engLtft); drawSmoothField(128, 180, 96, 26, buf, (fabsf(engLtft) > 12.0f) ? COL_RED : COL_AMBER, MR_DATUM, 12); }
}

void updateDtcDiagValues(bool forceRedraw) {
bool showCleared = (dtcClearedBanner && (millis() - dtcClearedMs < 2500));
if (!showCleared && dtcClearedBanner) { dtcClearedBanner = false; forceRedraw = true; }
int curHash = showCleared ? 9999 : (dtcCount + (dtcCount > 0 ? dtcCodes[0].length() * 100 : 0));
if (!forceRedraw && curHash == prevDtcHash) return;
prevDtcHash = curHash;
tft.fillRect(16, 76, 208, 114, COL_BG);
tft.setTextDatum(MC_DATUM); tft.setFreeFont(&FreeSansBold9pt7b);
if (showCleared) { tft.setTextColor(COL_GREEN_OK, COL_BG); tft.drawString("DTC CLEARED!", 120, 132); }
else if (dtcCount == 0) { tft.setTextColor(COL_GREEN_OK, COL_BG); tft.drawString("NO FAULT CODES", 120, 128); }
else { tft.setTextColor(COL_RED, COL_BG); for (int i = 0; i < dtcCount && i < 4; i++) tft.drawString(dtcCodes[i], 120, 96 + i * 24); }
tft.setTextDatum(TL_DATUM);
}
void updateOilServiceValues(bool forceRedraw) {
char buf[24];
bool showBanner = (oilResetBanner && (millis() - oilResetMs < 2500));
if (!showBanner && oilResetBanner) { oilResetBanner = false; forceRedraw = true; }
if (showBanner != prevOilBanner) { prevOilBanner = showBanner; forceRedraw = true; }
if (showBanner) {
tft.fillRect(16, 74, 208, 122, COL_BG);
tft.setTextDatum(MC_DATUM); tft.setFreeFont(&FreeSansBold9pt7b);
tft.setTextColor(COL_GREEN_OK, COL_BG);
tft.drawString("OIL COUNTER RESET!", 120, 134);
tft.setTextDatum(TL_DATUM);
return;
}
long curOilKm = (long)(oilKm + 0.5f);
if (forceRedraw || curOilKm != prevOilKm) {
prevOilKm = curOilKm;
uint16_t kmCol = (oilKm >= OIL_LIMIT_KM) ? COL_RED : COL_AMBER;
sprintf(buf, "%ld km", curOilKm);
drawSmoothField(20, 84, 200, 36, buf, kmCol, MC_DATUM, 18);
}
int curOilHrsX10 = (int)(oilHours * 10.0f + 0.5f);
if (forceRedraw || curOilHrsX10 != prevOilHrsX10) {
prevOilHrsX10 = curOilHrsX10;
uint16_t hrsCol = (oilHours >= OIL_LIMIT_HOURS) ? COL_RED : COL_AMBER;
sprintf(buf, "%.1f h", oilHours);
drawSmoothField(20, 148, 200, 34, buf, hrsCol, MC_DATUM, 18);
}
}
void setupCenterArea() {
  tft.fillRect(16, 52, 208, 166, COL_BG);
  if (wifiOtaActive) { drawWifiQrScreen(); return; }
  if (doorMask != 0) { drawCarDoors(doorMask, (flatTireIndex >= 0 && !tpmsAlertDismissed) ? flatTireIndex : -1); return; }
  if (flatTireIndex >= 0 && !tpmsAlertDismissed) { drawCarDoors(0, flatTireIndex); return; }
  if (millis() < oilDueBannerUntil) {
    tft.setTextDatum(MC_DATUM); tft.setFreeFont(&FreeSansBold9pt7b);
    tft.setTextColor(COL_RED, COL_BG); tft.drawString("OIL SERVICE DUE!", 120, 132);
    tft.setTextDatum(TL_DATUM); return;
  }

  if (centerPage == 0) {
    tft.setTextDatum(MC_DATUM); tft.setFreeFont(&FreeSansBold9pt7b); tft.setTextColor(COL_AMBER, COL_BG);
    tft.drawString("km/h", 120, 196); tft.setTextDatum(TL_DATUM); prevSpeed = -999;
  } else if (centerPage == 1) {
    // Нове компонування паливного екрана: зверху RANGE / FUEL, по центру INST, знизу AVG / USED
    tft.setTextFont(1); tft.setTextSize(1); tft.setTextColor(COL_AMBER, COL_BG);
    tft.setTextDatum(TL_DATUM); tft.drawString("RANGE", 16, 56);
    tft.setTextDatum(TR_DATUM); tft.drawString("FUEL L", 224, 56);
    tft.drawFastVLine(120, 56, 44, COL_AMBER);
    tft.setTextDatum(MC_DATUM); tft.drawString((vehicleSpeed == 0) ? "INST L/h" : "INST L/100", 120, 108);
    tft.setTextDatum(TL_DATUM); tft.drawString("AVG L/100", 16, 164);
    tft.setTextDatum(TR_DATUM); tft.drawString("USED L", 224, 164);
    tft.drawFastVLine(120, 164, 44, COL_AMBER); tft.setTextDatum(TL_DATUM);
    prevFuelX10 = prevUsedX10 = prevRange = prevAvgConsX10 = prevInstConsX10 = -999;
  } else if (centerPage == 2) {
    tft.setTextFont(1); tft.setTextSize(1); tft.setTextColor(COL_AMBER, COL_BG);
    tft.setTextDatum(TL_DATUM); tft.drawString("RPM", 16, 56); tft.drawString("IAT C", 16, 112); tft.drawString("STFT %", 16, 168);
    tft.setTextDatum(TR_DATUM); tft.drawString("MAP kPa", 224, 56); tft.drawString("IGN DEG", 224, 112); tft.drawString("LTFT %", 224, 168);
    tft.drawFastVLine(120, 56, 152, COL_AMBER); tft.setTextDatum(TL_DATUM);
    prevEngRpm = prevEngMap = prevEngIat = prevEngTimX10 = prevEngStftX10 = prevEngLtftX10 = -999;
    updateEngineLiveValues(true);
  } else if (centerPage == 3) {
    tft.setTextFont(1); tft.setTextSize(1); tft.setTextDatum(MC_DATUM);
    tft.setTextColor(COL_AMBER, COL_BG); tft.drawString("Z16YNG DIAGNOSTICS (DTC)", 120, 62);
    tft.drawFastHLine(20, 72, 200, COL_AMBER);
    tft.setTextColor(COL_WIFI_BLUE, COL_BG); tft.drawString("HOLD VOICE 3s TO CLEAR", 120, 204);
    tft.setTextDatum(TL_DATUM); prevDtcHash = -999; updateDtcDiagValues(true);
  } else {
    tft.setTextFont(1); tft.setTextSize(1); tft.setTextDatum(MC_DATUM);
    tft.setTextColor(COL_AMBER, COL_BG); tft.drawString("OIL SERVICE INTERVAL", 120, 62);
    tft.drawFastHLine(20, 72, 200, COL_AMBER);
    tft.drawString("ENGINE MOTO HOURS", 120, 134);
    tft.setTextColor(COL_WIFI_BLUE, COL_BG); tft.drawString("HOLD VOICE 3s TO RESET", 120, 204);
    tft.setTextDatum(TL_DATUM); prevOilKm = -999; prevOilHrsX10 = -999; prevOilBanner = false;
    updateOilServiceValues(true);
  }
}

void drawStaticLayout() { tft.fillScreen(COL_BG); drawGradientLine(44); drawGradientLine(223); setupCenterArea(); }

void updateValues(bool forceRedraw) {
  char buf[24];
  if (forceRedraw || coolantTemp != prevCoolant) {
    prevCoolant = coolantTemp;
    uint16_t tempCol = getTempGradientColor(coolantTemp);
    drawThermometerIcon(8, 12, tempCol); sprintf(buf, "%d", coolantTemp);
    drawSmoothField(26, 6, 46, 32, buf, tempCol, ML_DATUM, 18);
  }
  bool wifiChanged = ((int)wifiOtaActive != prevWifiOtaState);
  if (forceRedraw || (int)lowBeamOn != prevLowBeam || wifiChanged) {
    prevLowBeam = (int)lowBeamOn; prevWifiOtaState = (int)wifiOtaActive;
    if (wifiOtaActive) { drawLowBeamIcon(93, 12, lowBeamOn); drawWifiIcon(135, 16, true); }
    else { drawWifiIcon(135, 16, false); drawLowBeamIcon(103, 12, lowBeamOn); }
  }
  int voltX10 = (int)(batteryVolt * 10.0 + 0.5);
  if (forceRedraw || voltX10 != prevVoltX10) {
    prevVoltX10 = voltX10;
    uint16_t voltCol = (batteryVolt > 5.0 && (batteryVolt < 12.0 || batteryVolt > 15.2)) ? COL_RED : COL_AMBER;
    sprintf(buf, "%.1f", batteryVolt); drawSmoothField(138, 6, 70, 32, buf, voltCol, MR_DATUM, 18);
    drawBatteryIcon(212, 13, voltCol);
  }
  int activeTireAlert = (flatTireIndex >= 0 && !tpmsAlertDismissed) ? flatTireIndex : -1;
  static bool prevOilDueShown = false;
  bool oilDueShown = (millis() < oilDueBannerUntil);
  if (forceRedraw || wifiChanged || doorMask != prevDoorMask || centerPage != prevCenterPage || activeTireAlert != prevFlatTireIndex || oilDueShown != prevOilDueShown) {
    prevDoorMask = doorMask; prevCenterPage = centerPage; prevFlatTireIndex = activeTireAlert; prevOilDueShown = oilDueShown; setupCenterArea();
  }
  if (!wifiOtaActive && doorMask == 0 && activeTireAlert == -1 && !oilDueShown) {
    if (centerPage == 0) {
      if (forceRedraw || vehicleSpeed != prevSpeed) { prevSpeed = vehicleSpeed; sprintf(buf, "%d", vehicleSpeed); drawSmoothField(20, 88, 200, 84, buf, COL_AMBER, MC_DATUM, 8); }
    } else if (centerPage == 1) {
      rangeKm = (int)((fuelLiters / avgConsumption) * 100.0f + 0.5f);
      if (forceRedraw || rangeKm != prevRange) { prevRange = rangeKm; sprintf(buf, "%d km", rangeKm); drawSmoothField(16, 70, 96, 28, buf, COL_AMBER, ML_DATUM, 12); }
      int fuelX10 = (int)(fuelLiters * 10.0 + 0.5);
      if (forceRedraw || fuelX10 != prevFuelX10) { prevFuelX10 = fuelX10; sprintf(buf, "%.1f", fuelLiters); drawSmoothField(128, 70, 96, 28, buf, (fuelLiters <= 7.0f) ? COL_RED : COL_AMBER, MR_DATUM, 12); }
      float showInst = (vehicleSpeed == 0) ? instConsLph : instConsL100;
      int instX10 = (int)(showInst * 10.0 + 0.5) + ((vehicleSpeed == 0) ? 1000 : 0);
      if (forceRedraw || instX10 != prevInstConsX10) {
        prevInstConsX10 = instX10;
        tft.fillRect(60, 102, 120, 12, COL_BG);
        tft.setTextFont(1); tft.setTextSize(1); tft.setTextColor(COL_AMBER, COL_BG); tft.setTextDatum(MC_DATUM);
        tft.drawString((vehicleSpeed == 0) ? "INST L/h" : "INST L/100", 120, 108); tft.setTextDatum(TL_DATUM);
        sprintf(buf, "%.1f", showInst); drawSmoothField(24, 118, 192, 36, buf, COL_AMBER, MC_DATUM, 18);
      }
      int avgX10 = (int)(avgConsumption * 10.0 + 0.5);
      if (forceRedraw || avgX10 != prevAvgConsX10) { prevAvgConsX10 = avgX10; sprintf(buf, "%.1f", avgConsumption); drawSmoothField(16, 178, 96, 28, buf, COL_AMBER, ML_DATUM, 12); }
      int usedX10 = (int)(usedFuelLiters * 10.0 + 0.5);
      if (forceRedraw || usedX10 != prevUsedX10) { prevUsedX10 = usedX10; sprintf(buf, "%.1f", (float)usedFuelLiters); drawSmoothField(128, 178, 96, 28, buf, COL_AMBER, MR_DATUM, 12); }
    } else if (centerPage == 2) { updateEngineLiveValues(forceRedraw); }
    else if (centerPage == 3) { updateDtcDiagValues(forceRedraw); }
    else { updateOilServiceValues(forceRedraw); }
  }
  long tripX10 = (long)(tripOdo * 10.0 + 0.5);
  if (forceRedraw || tripX10 != prevTripX10) { prevTripX10 = tripX10; sprintf(buf, "%.1f", tripOdo); drawSmoothField(32, 238, 176, 34, buf, COL_AMBER, MC_DATUM, 18); }
  totalOdo = (long)exactTotalOdo;
  if (forceRedraw || totalOdo != prevOdo) { prevOdo = totalOdo; sprintf(buf, "%06ld", totalOdo); drawSmoothField(32, 278, 176, 34, buf, COL_AMBER, MC_DATUM, 18); }
}

void enterStandbySleep() {
  if (isSleeping) return;
  isSleeping = true; stopWifiOta();
  if (odoDirty) saveOdoToMemory();
  for (int b = getTargetBacklight(); b >= 0; b -= 15) { ledcWrite(0, b); delay(12); }
  ledcWrite(0, 0); tft.fillScreen(COL_BG); tft.writecommand(0x28); delay(20); tft.writecommand(0x10); delay(50);
}

void wakeUpQuietly() {
  if (!isSleeping) return;
  isSleeping = false; tft.writecommand(0x11); delay(120); tft.writecommand(0x29); tft.fillScreen(COL_BG);
  drawStaticLayout(); updateValues(true); ledcWrite(0, getTargetBacklight());
}

void wakeUpWithSplash() {
  if (isSleeping) { isSleeping = false; tft.writecommand(0x11); delay(120); tft.writecommand(0x29); }
  if (oilKm >= OIL_LIMIT_KM || oilHours >= OIL_LIMIT_HOURS) oilDueBannerUntil = millis() + 4500;
  drawOpelSplash(); drawStaticLayout(); updateValues(true);
}

void setup() {
  pinMode(BL_PIN, OUTPUT); digitalWrite(BL_PIN, LOW); Serial.begin(115200); pinMode(RESET_BTN_PIN, INPUT_PULLUP);
  pinMode(LS_CS_PIN, OUTPUT); digitalWrite(LS_CS_PIN, HIGH);
  pinMode(HS_CS_PIN, OUTPUT); digitalWrite(HS_CS_PIN, HIGH);

  prefs.begin("bc_opel", false);
  tripOdo = prefs.getFloat("tripOdo", 0.0f);
  exactTotalOdo = prefs.getDouble("totalOdo", (double)INITIAL_TOTAL_ODO);
  if (exactTotalOdo < (double)INITIAL_TOTAL_ODO) {
    exactTotalOdo = (double)INITIAL_TOTAL_ODO;
    prefs.putDouble("totalOdo", exactTotalOdo);
  }
  usedFuelLiters = prefs.getDouble("usedFuel", 0.0); avgConsumption = prefs.getFloat("avgCons", 7.8f);
  oilKm = prefs.getFloat("oilKm", 0.0f); oilHours = prefs.getFloat("oilHrs", 0.0f);
  tpmsCalibrated = prefs.getBool("tpmsCal", false);
  if (tpmsCalibrated) {
    for (int i = 0; i < 4; i++) { char k[8]; sprintf(k, "tRef%d", i); tpmsRefRatio[i] = prefs.getFloat(k, 1.0f); }
  }

  WiFi.mode(WIFI_OFF); ledcSetup(0, 5000, 8); ledcAttachPin(BL_PIN, 0); ledcWrite(0, 255);
  tft.init(); tft.setRotation(2);

  if (LS_CAN.begin(MCP_ANY, CAN_33K3BPS, MCP_8MHZ) == CAN_OK) { LS_CAN.setMode(MCP_NORMAL); lsCanReady = true; }
  if (HS_CAN.begin(MCP_ANY, CAN_500KBPS, MCP_8MHZ) == CAN_OK) { HS_CAN.setMode(MCP_NORMAL); hsCanReady = true; }

  isSleeping = false;
  doorWakeUntil = millis() + 6000;
  drawOpelSplash();
  drawStaticLayout();
  updateValues(true);
}

void loop() {
  uint8_t oldDoors = doorMask;
  readHSCAN(); readLSCAN(); checkHardwareResetButton();
  if (wifiOtaActive) { dnsServer.processNextRequest(); otaServer.handleClient(); }

  unsigned long now = millis();
  if (!canSynced) {
    if (now < doorWakeUntil || wifiOtaActiveif (millis() - lastDraw >= 200) { lastDraw = millis(); updateValues(false); }
} else if (!isSleeping) { enterStandbySleep(); }
delay(20); return;
}
if (ignitionOn && !prevIgnitionOn) { doorWakeUntil = 0; wakeUpWithSplash(); }
if (!ignitionOn && (doorMask != oldDoors)) { doorWakeUntil = now + 4000; if (isSleeping) wakeUpQuietly(); }
if (!ignitionOn && lightsOn && !prevLightsOn) { if (isSleeping) wakeUpQuietly(); }
prevIgnitionOn = ignitionOn;
if (ignitionOn || lightsOn || wifiOtaActive || (now < doorWakeUntil)) { if (isSleeping) wakeUpQuietly(); }
else { if (!isSleeping) enterStandbySleep(); }
if (isSleeping) { prevLightsOn = lightsOn; prevDimmerRaw = dimmerRaw; delay(20); return; }
if (lightsOn != prevLightsOn || (lightsOn && dimmerRaw != prevDimmerRaw)) { prevLightsOn = lightsOn; prevDimmerRaw = dimmerRaw; ledcWrite(0, getTargetBacklight()); }
if (millis() - lastTripCalc >= 1000) {
lastTripCalc = millis();
if (vehicleSpeed > 0) {
double distKm = vehicleSpeed / 3600.0;
tripOdo += (float)distKm;
exactTotalOdo += distKm;
oilKm += (float)distKm;
odoDirty = true;
}
if (ignitionOn && (engRpm > 400 || batteryVolt > 13.0f || vehicleSpeed > 0)) {
usedFuelLiters += (instConsLph / 3600.0);
oilHours += (1.0f / 3600.0f);
odoDirty = true;
}
}
if (odoDirty && ((vehicleSpeed == 0 && prevVehicleSpeed > 0) || (millis() - lastTripSave >= 10000))) saveOdoToMemory();
prevVehicleSpeed = vehicleSpeed;
if (millis() - lastDraw >= 200) { lastDraw = millis(); updateValues(false); }
}
