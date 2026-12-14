#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <mcp_can.h>
#include "driver/twai.h"
#include <Preferences.h>

TFT_eSPI tft = TFT_eSPI();
Preferences prefs;

#define HS_CAN_TX GPIO_NUM_21
#define HS_CAN_RX GPIO_NUM_22
const int MCP_CS_PIN  = 5;
const int MCP_INT_PIN = 27;
MCP_CAN LS_CAN(MCP_CS_PIN);
bool lsCanReady = false;

// --- НАЛАШТУВАННЯ (зберігаються у пам'яті) ---
int colorTheme = 0;           // 0: Янтарна, 1: Червона, 2: Синя
int gearboxType = 0;          // 0: MT, 1: AT, 2: AMT
bool hotThermostat = false;   // false: Cold (112/102), true: Hot (116/106)
bool showOutsideTemp = false; // false: IAT (впуск), true: Outside (вулиця)
uint16_t mainColor = 0xFBE0;

// --- ПАРАМЕТРИ АВТО ---
int coolantTemp = 92;
int atfTemp = 85;
int intakeTemp = 26;
int outsideTemp = 18;
float batteryVolt = 14.1;
int fuelLiters = 34;
int engineRPM = 0;
int vehicleSpeed = 0;
int cruiseSpeed = 0;
bool lowBeamOn = true;
int dashDimmer = 100;
bool sportMode = false;
bool winterMode = false;
bool amtFaultFF = false;

// Гістерезис перегріву (як у статті)
bool coolantOverheatLatched = false;
bool atfOverheatLatched = false;

// Одометр, 2 добові пробіги (до 10 000 км) та міжсервісний інтервал
long totalOdo = 184520;
float trip1 = 412.5;
float trip2 = 1280.4;
float serviceKmLeft = 4850.0;
float serviceHoursLeft = 185.0;
unsigned long lastOdoCalc = 0;

// --- iTPMS ---
uint16_t wheelSpd[4] = {0, 0, 0, 0};
float wheelCalib[4] = {1.0, 1.0, 1.0, 1.0};
bool tireLowAlert[4] = {false, false, false, false};
bool tpmsCalibrating = false;
uint32_t tpmsAccum[4] = {0, 0, 0, 0};
uint32_t tpmsSamples = 0;

// --- САМОДІАГНОСТИКА ---
String dtcList[8];
int dtcCount = 0;

// --- СТАН ІНТЕРФЕЙСУ ---
int currentScreen = 0; // 0: Головний, 1: Service/Trips, 2: iTPMS, 3: Diagnostic, 4: Setup
int lastRenderedScreen = -1;
int menuCursor = 0;
unsigned long lastDraw = 0;
unsigned long lastAlertChime = 0;
unsigned long btnPressTime = 0;
int lastBtnCode = 0;
bool btnLongHandled = false;

#define COL_BG        0x0000
#define COL_AMBER_HI  0xFBE0 // Яскравий янтарний (>90% або без світла)
#define COL_AMBER_LO  0xC9E0 // Ламповий приглушений янтарний (ближнє + димер <90%)
#define COL_RED       0xF800
#define COL_GREEN     0x07E0
#define COL_BLUE      0x04FF

void updateThemeColor() {
  if (colorTheme == 0) {
    mainColor = (lowBeamOn && dashDimmer < 90) ? COL_AMBER_LO : COL_AMBER_HI;
  } else if (colorTheme == 1) {
    mainColor = COL_RED;
  } else {
    mainColor = COL_BLUE;
  }
}

void sendChimeLS() {
  if (!lsCanReady) return;
  byte chimeData[8] = {0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  LS_CAN.sendMsgBuf(0x160, 0, 8, chimeData);
}

void checkWarnings() {
  // Гістерезис ОЖ: Cold (112 -> 102), Hot (116 -> 106)
  int hiCool = hotThermostat ? 116 : 112;
  int loCool = hotThermostat ? 106 : 102;
  if (coolantTemp >= hiCool) coolantOverheatLatched = true;
  else if (coolantTemp <= loCool) coolantOverheatLatched = false;

  // Гістерезис АКПП: 120 -> 116
  if (gearboxType == 1) {
    if (atfTemp >= 120) atfOverheatLatched = true;
    else if (atfTemp <= 116) atfOverheatLatched = false;
  } else {
    atfOverheatLatched = false;
  }

  // Напруга АКБ: на заведеному (<12.8 або >15.2), на заглушеному (<11.5)
  bool badVolt = false;
  if (batteryVolt > 5.0) {
    if (engineRPM > 400) badVolt = (batteryVolt < 12.8 || batteryVolt > 15.2);
    else badVolt = (batteryVolt < 11.5);
  }

  bool flatTire = (tireLowAlert[0] || tireLowAlert[1] || tireLowAlert[2] || tireLowAlert[3]);
  bool serviceDue = (serviceKmLeft <= 0 || serviceHoursLeft <= 0);

  if ((coolantOverheatLatched || atfOverheatLatched || flatTire || serviceDue) && (millis() - lastAlertChime > 15000)) {
    lastAlertChime = millis();
    sendChimeLS();
  }
}

void processTPMS() {
  if (vehicleSpeed < 25 || vehicleSpeed > 130) return;
  if (wheelSpd[0] == 0 || wheelSpd[1] == 0 || wheelSpd[2] == 0 || wheelSpd[3] == 0) return;

  if (tpmsCalibrating) {
    for (int i = 0; i < 4; i++) tpmsAccum[i] += wheelSpd[i];
    tpmsSamples++;
    if (tpmsSamples >= 200) {
      float avg = (tpmsAccum[0] + tpmsAccum[1] + tpmsAccum[2] + tpmsAccum[3]) / 4.0;
      for (int i = 0; i < 4; i++) {
        wheelCalib[i] = avg / (float)tpmsAccum[i];
        tireLowAlert[i] = false;
      }
      prefs.putBytes("tpmsCal", wheelCalib, sizeof(wheelCalib));
      tpmsCalibrating = false;
      sendChimeLS();
    }
    return;
  }

  float norm[4];
  float mean = 0;
  for (int i = 0; i < 4; i++) {
    norm[i] = wheelSpd[i] * wheelCalib[i];
    mean += norm[i];
  }
  mean /= 4.0;

  for (int i = 0; i < 4; i++) {
    if ((norm[i] - mean) / mean > 0.0045) tireLowAlert[i] = true;
  }
}

void requestOBD_DTC() {
  dtcCount = 0;
  twai_message_t tx_msg = {};
  tx_msg.identifier = 0x7DF;
  tx_msg.data_length_code = 8;
  tx_msg.data[0] = 0x01;
  tx_msg.data[1] = 0x03;
  twai_transmit(&tx_msg, pdMS_TO_TICKS(10));
}

void clearOBD_DTC() {
  twai_message_t tx_msg = {};
  tx_msg.identifier = 0x7DF;
  tx_msg.data_length_code = 8;
  tx_msg.data[0] = 0x01;
  tx_msg.data[1] = 0x04;
  twai_transmit(&tx_msg, pdMS_TO_TICKS(10));
  dtcCount = 0;
  sendChimeLS();
}

String decodeDTC(uint8_t b1, uint8_t b2) {
  const char types[4] = {'P', 'C', 'B', 'U'};
  char typeChar = types[(b1 >> 6) & 0x03];
  uint16_t code = ((b1 & 0x3F) << 8) | b2;
  char buf[8];
  sprintf(buf, "%c%04X", typeChar, code);
  return String(buf);
}

void handleSteeringButton(int btn, bool pressed) {
  if (pressed && lastBtnCode == 0) {
    btnPressTime = millis();
    lastBtnCode = btn;
    btnLongHandled = false;
  } else if (pressed && lastBtnCode == btn && !btnLongHandled) {
    if (millis() - btnPressTime > 800) {
      btnLongHandled = true;
      lastRenderedScreen = -1;
      if (currentScreen == 4) {
        if (menuCursor == 0) colorTheme = (colorTheme + 1) % 3;
        else if (menuCursor == 1) gearboxType = (gearboxType + 1) % 3;
        else if (menuCursor == 2) hotThermostat = !hotThermostat;
        else if (menuCursor == 3) showOutsideTemp = !showOutsideTemp;
        else if (menuCursor == 4) { trip1 = 0.0; prefs.putFloat("trip1", 0.0); }
        else if (menuCursor == 5) { trip2 = 0.0; prefs.putFloat("trip2", 0.0); }
        else if (menuCursor == 6) {
          serviceKmLeft = 8000.0; serviceHoursLeft = 250.0;
          prefs.putFloat("srvKm", serviceKmLeft); prefs.putFloat("srvHr", serviceHoursLeft);
        }
        else if (menuCursor == 7) {
          tpmsCalibrating = true; tpmsSamples = 0;
          for (int i = 0; i < 4; i++) { tpmsAccum[i] = 0; tireLowAlert[i] = false; }
          currentScreen = 2;
        }
        else if (menuCursor == 8) {
          prefs.putInt("theme", colorTheme);
          prefs.putInt("gearbox", gearboxType);
          prefs.putBool("thermo", hotThermostat);
          prefs.putBool("outTemp", showOutsideTemp);
          currentScreen = 0;
        }
      } else if (currentScreen == 3) {
        clearOBD_DTC();
      } else {
        currentScreen = 4;
        menuCursor = 0;
      }
    }
  } else if (!pressed && lastBtnCode != 0) {
    if (!btnLongHandled) {
      lastRenderedScreen = -1;
      if (currentScreen == 4) {
        if (lastBtnCode == 1) menuCursor = (menuCursor > 0) ? menuCursor - 1 : 8;
        if (lastBtnCode == 2) menuCursor = (menuCursor + 1) % 9;
      } else {
        if (lastBtnCode == 1) currentScreen = (currentScreen > 0) ? currentScreen - 1 : 3;
        if (lastBtnCode == 2) currentScreen = (currentScreen + 1) % 4;
        if (currentScreen == 3) requestOBD_DTC();
      }
    }
    lastBtnCode = 0;
  }
}

void readHSCAN() {
  twai_message_t msg;
  while (twai_receive(&msg, 0) == ESP_OK) {
    switch (msg.identifier) {
      case 0x108:
        engineRPM = ((msg.data[1] << 8) | msg.data[2]) / 4;
        vehicleSpeed = ((msg.data[4] << 8) | msg.data[5]) / 128;
        break;
      case 0x145:
        coolantTemp = msg.data[1] - 40;
        intakeTemp  = msg.data[3] - 40;
        break;
      case 0x260:
        wheelSpd[0] = (msg.data[0] << 8) | msg.data[1];
        wheelSpd[1] = (msg.data[2] << 8) | msg.data[3];
        wheelSpd[2] = (msg.data[4] << 8) | msg.data[5];
        wheelSpd[3] = (msg.data[6] << 8) | msg.data[7];
        processTPMS();
        break;
      case 0x350:
        cruiseSpeed = (msg.data[0] & 0x04) ? msg.data[1] : 0;
        break;
      case 0x4E8:
        atfTemp = msg.data[2] - 40;
        sportMode = (msg.data[0] & 0x02);
        winterMode = (msg.data[0] & 0x04);
        amtFaultFF = (msg.data[0] & 0x80);
        break;
      case 0x7E8:
        if (msg.data[1] == 0x43) {
          dtcCount = 0;
          for (int i = 2; i < 7; i += 2) {
            if ((msg.data[i] != 0 || msg.data[i + 1] != 0) && dtcCount < 8) {
              dtcList[dtcCount++] = decodeDTC(msg.data[i], msg.data[i + 1]);
            }
          }
        }
        break;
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
    switch (rxId) {
      case 0x175:
        batteryVolt = buf[1] / 10.0;
        break;
      case 0x206:
        if (buf[0] == 0x01) handleSteeringButton(1, true);
        else if (buf[0] == 0x02) handleSteeringButton(2, true);
        else handleSteeringButton(0, false);
        break;
      case 0x230:
        lowBeamOn = (buf[1] & 0x04);
        dashDimmer = map(buf[2], 0, 255, 0, 100);
        break;
      case 0x375:
        fuelLiters = buf[1] / 2;
        outsideTemp = (buf[3] / 2) - 40;
        break;
      case 0x510:
        totalOdo = ((long)buf[1] << 16) | ((long)buf[2] << 8) | buf[3];
        break;
    }
  }
}
// --- ФІРМОВІ ВЕКТОРНІ ІКОНКИ OPEL (БЕЗ КОЛХОЗНИХ РАМОК) ---
void drawHeadlightIcon(int x, int y, uint16_t col) {
  tft.fillCircle(x + 13, y + 9, 7, col);
  tft.fillRect(x + 13, y + 2, 8, 15, COL_BG);
  tft.drawFastVLine(x + 13, y + 2, 15, col);
  for (int i = 0; i < 3; i++) {
    tft.drawLine(x + 2, y + 4 + i * 5, x + 9, y + 6 + i * 5, col);
  }
}

void drawThermometerIcon(int x, int y, uint16_t col) {
  tft.drawRoundRect(x + 4, y, 6, 16, 3, col);
  tft.fillCircle(x + 7, y + 17, 5, col);
  tft.fillRect(x + 6, y + 5, 2, 11, col);
  for (int i = 0; i < 3; i++) tft.drawFastHLine(x + 11, y + 3 + i * 4, 4, col);
}

void drawBatteryIcon(int x, int y, uint16_t col) {
  tft.drawRect(x, y + 3, 22, 13, col);
  tft.fillRect(x + 3, y, 4, 3, col);
  tft.fillRect(x + 15, y, 4, 3, col);
  tft.drawFastHLine(x + 14, y + 9, 5, col);
  tft.drawFastVLine(x + 16, y + 7, 5, col);
  tft.drawFastHLine(x + 3, y + 9, 4, col);
}

void drawFuelPumpIcon(int x, int y, uint16_t col) {
  tft.fillRoundRect(x + 2, y + 2, 12, 17, 2, col);
  tft.fillRect(x + 4, y + 4, 8, 5, COL_BG);
  tft.drawLine(x + 14, y + 5, x + 17, y + 8, col);
  tft.drawFastVLine(x + 17, y + 8, 9, col);
  tft.drawFastHLine(x + 14, y + 17, 3, col);
}

void drawGearIcon(int x, int y, uint16_t col) {
  tft.drawCircle(x + 9, y + 9, 7, col);
  tft.drawCircle(x + 9, y + 9, 3, col);
  for (int i = 0; i < 4; i++) {
    tft.drawFastVLine(x + 8 + (i % 2), y, 19, col);
    tft.drawFastHLine(x, y + 8 + (i % 2), 19, col);
  }
}

void drawCruiseIcon(int x, int y, uint16_t col) {
  tft.drawCircle(x + 10, y + 10, 9, col);
  tft.fillRect(x, y + 14, 21, 7, COL_BG);
  tft.drawLine(x + 10, y + 10, x + 16, y + 5, col);
}

// --- ГОЛОВНИЙ ЕКРАН (СТРОГИЙ ШТАТНИЙ СТИЛЬ OPEL GID/CID) ---
void drawMainScreen(bool fullRedraw) {
  updateThemeColor();
  if (fullRedraw) {
    tft.fillScreen(COL_BG);
    // Тонкі заводські розділювальні лінії (як у штатному БК)
    tft.drawFastHLine(8, 34, 224, mainColor);
    tft.drawFastHLine(8, 122, 224, mainColor);
    tft.drawFastVLine(120, 128, 74, mainColor);
    tft.drawFastHLine(8, 208, 224, mainColor);
    tft.drawFastHLine(8, 252, 224, mainColor);
  }

  // 1. ВЕРХНІЙ РЯДОК: [Ближнє світло]   [Селектор КПП]   [IAT / Впуск]
  if (lowBeamOn) drawHeadlightIcon(10, 8, COL_GREEN);
  else tft.fillRect(8, 6, 26, 22, COL_BG);

  tft.setFreeFont(&FreeSansBold12pt7b);
  tft.setTextColor(mainColor, COL_BG);
  tft.setTextPadding(84);
  tft.setCursor(82, 25);
  if (gearboxType == 0) tft.print("MT");
  else if (gearboxType == 1) {
    if (sportMode) tft.print("AT S");
    else if (winterMode) tft.print("AT W");
    else tft.print("AT");
  } else {
    if (amtFaultFF) { tft.setTextColor(COL_RED, COL_BG); tft.print("FF"); }
    else tft.print("AMT");
  }

  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setTextColor(mainColor, COL_BG);
  tft.setTextPadding(65);
  tft.setCursor(166, 24);
  tft.printf("%s %dC", showOutsideTemp ? "OUT" : "IAT", showOutsideTemp ? outsideTemp : intakeTemp);

  // 2. ЦЕНТРАЛЬНИЙ ВЕЛИКИЙ БЛОК: ТЕМПЕРАТУРА ДВИГУНА (ОЖ)
  uint16_t coolCol = coolantOverheatLatched ? COL_RED : mainColor;
  drawThermometerIcon(16, 66, coolCol);
  tft.setTextColor(coolCol, COL_BG);
  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setCursor(40, 62);
  tft.print("ENGINE");
  tft.setCursor(40, 86);
  tft.print("TEMP");

  tft.setTextPadding(118);
  tft.setFreeFont(&FreeSansBold24pt7b);
  tft.setCursor(108, 94);
  tft.printf("%d", coolantTemp);
  tft.setFreeFont(&FreeSansBold12pt7b);
  tft.print(" C");

  // 3. СЕРЕДНІЙ БЛОК (ЛІВОРУЧ): НАПРУГА АКБ З КОЛЬОРОВИМ АЛАРМОМ
  bool badVolt = false;
  if (batteryVolt > 5.0) {
    if (engineRPM > 400) badVolt = (batteryVolt < 12.8 || batteryVolt > 15.2);
    else badVolt = (batteryVolt < 11.5);
  }
  uint16_t voltCol = badVolt ? COL_RED : mainColor;
  drawBatteryIcon(12, 134, voltCol);
  tft.setTextColor(voltCol, COL_BG);
  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setCursor(40, 148);
  tft.print("BATT");

  tft.setTextPadding(98);
  tft.setFreeFont(&FreeSansBold18pt7b);
  tft.setCursor(14, 190);
  tft.printf("%.1fV", batteryVolt);

  // 4. СЕРЕДНІЙ БЛОК (ПРАВОРУЧ): ЗАЛИШОК ПАЛИВА (MT/AMT) АБО ТЕМПЕРАТУРА АКПП (AT)
  if (gearboxType == 1) {
    uint16_t atfCol = atfOverheatLatched ? COL_RED : mainColor;
    drawGearIcon(130, 132, atfCol);
    tft.setTextColor(atfCol, COL_BG);
    tft.setFreeFont(&FreeSansBold9pt7b);
    tft.setCursor(156, 148);
    tft.print("ATF");
    tft.setTextPadding(98);
    tft.setFreeFont(&FreeSansBold18pt7b);
    tft.setCursor(132, 190);
    tft.printf("%d C", atfTemp);
  } else {
    drawFuelPumpIcon(130, 132, mainColor);
    tft.setTextColor(mainColor, COL_BG);
    tft.setFreeFont(&FreeSansBold9pt7b);
    tft.setCursor(156, 148);
    tft.print("FUEL");
    tft.setTextPadding(98);
    tft.setFreeFont(&FreeSansBold18pt7b);
    tft.setCursor(132, 190);
    tft.printf("%d L", fuelLiters);
  }

  // 5. РЯДОК КРУЇЗ-КОНТРОЛЮ (ЗАДАНА ШВИДКІСТЬ)
  drawCruiseIcon(14, 220, mainColor);
  tft.setTextColor(mainColor, COL_BG);
  tft.setTextPadding(185);
  tft.setFreeFont(&FreeSansBold12pt7b);
  tft.setCursor(44, 238);
  if (cruiseSpeed > 0) tft.printf("CRUISE  %d km/h", cruiseSpeed);
  else tft.print("CRUISE  ---");

  // 6. НИЖНІЙ БЛОК ОДОМЕТРА ТА ДОБОВОГО ПРОБІГУ (ДО 10 000 КМ)
  tft.setTextPadding(220);
  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setCursor(12, 274);
  tft.printf("TRIP 1: %.1f km", trip1);

  tft.setFreeFont(&FreeSansBold12pt7b);
  tft.setCursor(12, 306);
  tft.printf("ODO %06ld km", totalOdo);
  tft.setTextPadding(0);
}

// --- ЕКРАН 1: СЕРВІСНИЙ ІНТЕРВАЛ ТА 2 ДОБОВИХ ПРОБІГИ ---
void drawServiceScreen(bool fullRedraw) {
  updateThemeColor();
  if (fullRedraw) {
    tft.fillScreen(COL_BG);
    tft.setTextColor(mainColor, COL_BG);
    tft.setFreeFont(&FreeSansBold9pt7b);
    tft.setCursor(38, 24);
    tft.print("SERVICE & TRIPS");
    tft.drawFastHLine(8, 34, 224, mainColor);
    tft.drawFastHLine(8, 165, 224, mainColor);
  }

  tft.setTextPadding(215);
  tft.setTextColor(mainColor, COL_BG);
  tft.setFreeFont(&FreeSansBold12pt7b);
  tft.setCursor(14, 72);
  tft.printf("TRIP 1: %.1f km", trip1);
  tft.setCursor(14, 112);
  tft.printf("TRIP 2: %.1f km", trip2);

  uint16_t srvCol = (serviceKmLeft <= 0 || serviceHoursLeft <= 0) ? COL_RED : mainColor;
  tft.setTextColor(srvCol, COL_BG);
  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setCursor(14, 195);
  tft.print("SERVICE INTERVAL LEFT:");
  tft.setFreeFont(&FreeSansBold12pt7b);
  tft.setCursor(14, 232);
  tft.printf("%.0f km / %.0f h", serviceKmLeft, serviceHoursLeft);
  tft.setTextPadding(0);
}

// --- ЕКРАН 2: iTPMS (КОНТРОЛЬ ТИСКУ В ШИНАХ) ---
void drawTPMSScreen(bool fullRedraw) {
  updateThemeColor();
  if (fullRedraw) {
    tft.fillScreen(COL_BG);
    tft.setTextColor(mainColor, COL_BG);
    tft.setFreeFont(&FreeSansBold9pt7b);
    tft.setCursor(45, 24);
    tft.print("iTPMS MONITOR");
    tft.drawFastHLine(8, 34, 224, mainColor);

    tft.drawRoundRect(82, 65, 76, 175, 18, mainColor);
    tft.drawRoundRect(92, 95, 56, 35, 6, mainColor);
    tft.drawRoundRect(92, 185, 56, 28, 6, mainColor);
  }

  int wx[4] = {48, 166, 48, 166};
  int wy[4] = {85, 85, 185, 185};
  const char* wName[4] = {"FL", "FR", "RL", "RR"};

  tft.setFreeFont(&FreeSansBold9pt7b);
  for (int i = 0; i < 4; i++) {
    uint16_t wCol = tpmsCalibrating ? COL_AMBER_HI : (tireLowAlert[i] ? COL_RED : COL_GREEN);
    tft.fillRoundRect(wx[i], wy[i], 26, 44, 5, wCol);
    tft.setTextColor(wCol, COL_BG);
    tft.setCursor(wx[i] - 4, wy[i] - 6);
    tft.print(wName[i]);
  }

  tft.setTextPadding(210);
  tft.setTextColor(mainColor, COL_BG);
  tft.setCursor(18, 285);
  if (tpmsCalibrating) tft.printf("Calibrating: %lu%%", (tpmsSamples * 100) / 200);
  else tft.print("Pressures OK (ABS)");
  tft.setTextPadding(0);
}

// --- ЕКРАН 3: DIAGNOSTIC MODE (ПОМИЛКИ ДВС) ---
void drawDiagScreen(bool fullRedraw) {
  updateThemeColor();
  if (fullRedraw) {
    tft.fillScreen(COL_BG);
    tft.setTextColor(mainColor, COL_BG);
    tft.setFreeFont(&FreeSansBold9pt7b);
    tft.setCursor(32, 24);
    tft.print("DIAGNOSTIC MODE");
    tft.drawFastHLine(8, 34, 224, mainColor);
    tft.setCursor(15, 298);
    tft.print("Hold wheel: Clear DTC");
  }

  if (dtcCount == 0) {
    tft.setTextColor(COL_GREEN, COL_BG);
    tft.setFreeFont(&FreeSansBold12pt7b);
    tft.setCursor(38, 155);
    tft.print("NO FAULTS");
  } else {
    tft.setTextColor(COL_RED, COL_BG);
    tft.setFreeFont(&FreeSansBold12pt7b);
    for (int i = 0; i < dtcCount; i++) {
      tft.setCursor(25, 65 + i * 32);
      tft.printf("%d. %s", i + 1, dtcList[i].c_str());
    }
  }
}

// --- ЕКРАН 4: SETUP MENU ---
void drawSetupScreen() {
  updateThemeColor();
  tft.fillScreen(COL_BG);
  tft.setTextColor(mainColor, COL_BG);
  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setCursor(62, 24);
  tft.print("SETUP MENU");
  tft.drawFastHLine(8, 34, 224, mainColor);

  const char* themes[3] = {"AMBER", "RED", "BLUE"};
  const char* boxes[3]  = {"MT", "AT", "AMT"};

  char items[9][24];
  sprintf(items[0], "Theme: %s", themes[colorTheme]);
  sprintf(items[1], "Gearbox: %s", boxes[gearboxType]);
  sprintf(items[2], "Thermo: %s", hotThermostat ? "HOT 116" : "COLD 112");
  sprintf(items[3], "Temp2: %s", showOutsideTemp ? "OUTSIDE" : "INTAKE");
  sprintf(items[4], "Reset TRIP 1");
  sprintf(items[5], "Reset TRIP 2");
  sprintf(items[6], "Reset Service");
  sprintf(items[7], "Calibrate iTPMS");
  sprintf(items[8], "SAVE & EXIT");

  for (int i = 0; i < 9; i++) {
    int y = 56 + i * 28;
    if (i == menuCursor) {
      tft.fillRoundRect(8, y - 17, 224, 23, 4, mainColor);
      tft.setTextColor(COL_BG, mainColor);
    } else {
      tft.setTextColor(mainColor, COL_BG);
    }
    tft.setCursor(16, y);
    tft.print(items[i]);
  }
}

void setup() {
  Serial.begin(115200);

  tft.init();
  tft.setRotation(0);
  tft.fillScreen(COL_BG);

  prefs.begin("bc_opel", false);
  colorTheme = prefs.getInt("theme", 0);
  gearboxType = prefs.getInt("gearbox", 0);
  hotThermostat = prefs.getBool("thermo", false);
  showOutsideTemp = prefs.getBool("outTemp", false);
  trip1 = prefs.getFloat("trip1", 0.0);
  trip2 = prefs.getFloat("trip2", 0.0);
  serviceKmLeft = prefs.getFloat("srvKm", 8000.0);
  serviceHoursLeft = prefs.getFloat("srvHr", 250.0);
  if (prefs.getBytesLength("tpmsCal") == sizeof(wheelCalib)) {
    prefs.getBytes("tpmsCal", wheelCalib, sizeof(wheelCalib));
  }

  drawMainScreen(true);
  lastRenderedScreen = 0;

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
  checkWarnings();

  if (millis() - lastOdoCalc >= 1000) {
    lastOdoCalc = millis();
    if (engineRPM > 400) {
      float hr = 1.0 / 3600.0;
      float km = vehicleSpeed / 3600.0;
      trip1 += km;
      trip2 += km;
      if (trip1 >= 10000.0) trip1 = 0.0;
      if (trip2 >= 10000.0) trip2 = 0.0;
      serviceKmLeft -= km;
      serviceHoursLeft -= hr;
    }
  }

  if (millis() - lastDraw >= 250) {
    lastDraw = millis();
    bool full = (currentScreen != lastRenderedScreen);
    lastRenderedScreen = currentScreen;

    if (currentScreen == 0) drawMainScreen(full);
    else if (currentScreen == 1) drawServiceScreen(full);
    else if (currentScreen == 2) drawTPMSScreen(full);
    else if (currentScreen == 3) drawDiagScreen(full);
    else if (currentScreen == 4) drawSetupScreen();
  }
}
