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

int colorTheme = 0;
int gearboxType = 0;
bool hotThermostat = false;
bool showOutsideTemp = false;
uint16_t mainColor = 0xFBE0;

int coolantTemp = 92;
int atfTemp = 84;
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

long totalOdo = 184520;
float tripA = 0.0;
float tripB = 0.0;
float engineHours = 0.0;
unsigned long lastOdoCalc = 0;

uint16_t wheelSpd[4] = {0, 0, 0, 0};
float wheelCalib[4] = {1.0, 1.0, 1.0, 1.0};
bool tireLowAlert[4] = {false, false, false, false};
bool tpmsCalibrating = false;
uint32_t tpmsAccum[4] = {0, 0, 0, 0};
uint32_t tpmsSamples = 0;

String dtcList[8];
int dtcCount = 0;

int currentScreen = 0;
int lastRenderedScreen = -1;
int menuCursor = 0;
unsigned long lastDraw = 0;
unsigned long lastAlertChime = 0;
unsigned long btnPressTime = 0;
int lastBtnCode = 0;
bool btnLongHandled = false;

#define COL_BG        0x0000
#define COL_AMBER_HI  0xFBE0
#define COL_AMBER_LO  0xC9E0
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
  int maxCoolant = hotThermostat ? 116 : 112;
  bool overheat = (coolantTemp >= maxCoolant) || (gearboxType == 1 && atfTemp >= 120);
  bool badVolt  = (batteryVolt > 5.0 && (batteryVolt < 12.8 || batteryVolt > 15.2));
  bool flatTire = (tireLowAlert[0] || tireLowAlert[1] || tireLowAlert[2] || tireLowAlert[3]);

  if ((overheat || badVolt || flatTire) && (millis() - lastAlertChime > 15000)) {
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
    if ((norm[i] - mean) / mean > 0.0045) {
      tireLowAlert[i] = true;
    }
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
      if (currentScreen == 3) {
        if (menuCursor == 0) colorTheme = (colorTheme + 1) % 3;
        else if (menuCursor == 1) gearboxType = (gearboxType + 1) % 3;
        else if (menuCursor == 2) hotThermostat = !hotThermostat;
        else if (menuCursor == 3) showOutsideTemp = !showOutsideTemp;
        else if (menuCursor == 4) { tripA = 0.0; prefs.putFloat("tripA", 0.0); }
        else if (menuCursor == 5) { tripB = 0.0; prefs.putFloat("tripB", 0.0); }
        else if (menuCursor == 6) {
          tpmsCalibrating = true;
          tpmsSamples = 0;
          for (int i = 0; i < 4; i++) { tpmsAccum[i] = 0; tireLowAlert[i] = false; }
          currentScreen = 1;
        } else if (menuCursor == 7) {
          prefs.putInt("theme", colorTheme);
          prefs.putInt("gearbox", gearboxType);
          prefs.putBool("thermo", hotThermostat);
          prefs.putBool("outTemp", showOutsideTemp);
          currentScreen = 0;
        }
      } else if (currentScreen == 2) {
        clearOBD_DTC();
      } else {
        currentScreen = 3;
        menuCursor = 0;
      }
    }
  } else if (!pressed && lastBtnCode != 0) {
    if (!btnLongHandled) {
      lastRenderedScreen = -1;
      if (currentScreen == 3) {
        if (lastBtnCode == 1) menuCursor = (menuCursor > 0) ? menuCursor - 1 : 7;
        if (lastBtnCode == 2) menuCursor = (menuCursor + 1) % 8;
      } else {
        if (lastBtnCode == 1) currentScreen = (currentScreen > 0) ? currentScreen - 1 : 2;
        if (lastBtnCode == 2) currentScreen = (currentScreen + 1) % 3;
        if (currentScreen == 2) requestOBD_DTC();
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
void drawHeadlightIcon(int x, int y, uint16_t col) {
  tft.fillCircle(x + 12, y + 8, 6, col);
  tft.fillRect(x + 12, y + 2, 7, 13, COL_BG);
  tft.drawFastVLine(x + 12, y + 2, 13, col);
  for (int i = 0; i < 3; i++) {
    tft.drawLine(x + 2, y + 3 + i * 5, x + 8, y + 5 + i * 5, col);
  }
}

void drawMainScreen(bool fullRedraw) {
  updateThemeColor();
  if (fullRedraw) {
    tft.fillScreen(COL_BG);
    tft.drawFastHLine(0, 34, 240, mainColor);
    tft.drawRoundRect(6, 42, 228, 78, 8, mainColor);
    tft.drawRoundRect(6, 128, 110, 68, 8, mainColor);
    tft.drawRoundRect(124, 128, 110, 68, 8, mainColor);
    tft.drawRoundRect(6, 204, 228, 42, 8, mainColor);
    tft.drawFastHLine(0, 254, 240, mainColor);

    tft.setFreeFont(&FreeSansBold9pt7b);
    tft.setTextColor(mainColor, COL_BG);
    tft.setCursor(16, 62);
    tft.print("COOLANT");
    tft.setCursor(16, 108);
    tft.print("TEMP");
    tft.setCursor(14, 146);
    tft.print("BATT V");
    tft.setCursor(132, 146);
    tft.print(gearboxType == 1 ? "ATF TEMP" : "FUEL");
  }

  if (lowBeamOn) drawHeadlightIcon(8, 9, COL_GREEN);
  else tft.fillRect(6, 6, 24, 22, COL_BG);

  tft.setTextPadding(60);
  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setTextColor(mainColor, COL_BG);
  tft.setCursor(98, 23);
  if (gearboxType == 0) tft.print("MT");
  else if (gearboxType == 1) tft.print(sportMode ? "AT:S" : (winterMode ? "AT:W" : "AT"));
  else tft.print("AMT");

  tft.setCursor(168, 23);
  tft.printf("%d C", showOutsideTemp ? outsideTemp : intakeTemp);

  int maxCoolant = hotThermostat ? 116 : 112;
  uint16_t tempCol = (coolantTemp >= maxCoolant) ? COL_RED : mainColor;
  tft.setTextColor(tempCol, COL_BG);
  tft.setTextPadding(110);
  tft.setFreeFont(&FreeSansBold24pt7b);
  tft.setCursor(115, 98);
  tft.printf("%d C", coolantTemp);

  uint16_t voltCol = (batteryVolt > 5.0 && (batteryVolt < 12.8 || batteryVolt > 15.2)) ? COL_RED : mainColor;
  tft.setTextColor(voltCol, COL_BG);
  tft.setTextPadding(90);
  tft.setFreeFont(&FreeSansBold18pt7b);
  tft.setCursor(14, 184);
  tft.printf("%.1f", batteryVolt);

  tft.setTextColor(mainColor, COL_BG);
  tft.setCursor(132, 184);
  if (gearboxType == 1) tft.printf("%d C", atfTemp);
  else tft.printf("%d L", fuelLiters);

  tft.setTextPadding(210);
  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setCursor(16, 230);
  if (cruiseSpeed > 0) tft.printf("CRUISE: %d km/h", cruiseSpeed);
  else tft.printf("ENG HOURS: %.1f h", engineHours);

  tft.setTextPadding(105);
  tft.setCursor(10, 274);
  tft.printf("A: %.1f", tripA);
  tft.setCursor(125, 274);
  tft.printf("B: %.1f", tripB);

  tft.setTextPadding(220);
  tft.setFreeFont(&FreeSansBold12pt7b);
  tft.setCursor(10, 308);
  tft.printf("ODO %06ld km", totalOdo);
  tft.setTextPadding(0);
}

void drawTPMSScreen(bool fullRedraw) {
  updateThemeColor();
  if (fullRedraw) {
    tft.fillScreen(COL_BG);
    tft.setTextColor(mainColor, COL_BG);
    tft.setFreeFont(&FreeSansBold9pt7b);
    tft.setCursor(45, 22);
    tft.print("iTPMS MONITOR");
    tft.drawFastHLine(0, 32, 240, mainColor);

    tft.drawRoundRect(82, 65, 76, 175, 18, mainColor);
    tft.drawRoundRect(92, 95, 56, 35, 6, mainColor);
    tft.drawRoundRect(92, 185, 56, 28, 6, mainColor);
    tft.setCursor(18, 300);
    tft.print("Hold wheel -> Setup");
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

  tft.setTextPadding(200);
  tft.setTextColor(mainColor, COL_BG);
  tft.setCursor(18, 275);
  if (tpmsCalibrating) tft.printf("Calibrating: %d%%", (tpmsSamples * 100) / 200);
  else tft.print("Status: Active (ABS)");
  tft.setTextPadding(0);
}

void drawDiagScreen(bool fullRedraw) {
  updateThemeColor();
  if (fullRedraw) {
    tft.fillScreen(COL_BG);
    tft.setTextColor(mainColor, COL_BG);
    tft.setFreeFont(&FreeSansBold9pt7b);
    tft.setCursor(32, 22);
    tft.print("ECU DIAGNOSTICS");
    tft.drawFastHLine(0, 32, 240, mainColor);
    tft.setCursor(15, 298);
    tft.print("Hold UP/DN: Clear DTC");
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

void drawSetupScreen() {
  updateThemeColor();
  tft.fillScreen(COL_BG);
  tft.setTextColor(mainColor, COL_BG);
  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setCursor(55, 22);
  tft.print("SETUP MENU");
  tft.drawFastHLine(0, 32, 240, mainColor);

  const char* themes[3] = {"AMBER", "RED", "BLUE"};
  const char* boxes[3]  = {"MT", "AT", "AMT"};

  char items[8][24];
  sprintf(items[0], "Theme: %s", themes[colorTheme]);
  sprintf(items[1], "Gearbox: %s", boxes[gearboxType]);
  sprintf(items[2], "Thermo: %s", hotThermostat ? "HOT 116" : "COLD 112");
  sprintf(items[3], "Temp2: %s", showOutsideTemp ? "OUTSIDE" : "INTAKE");
  sprintf(items[4], "Reset TRIP A");
  sprintf(items[5], "Reset TRIP B");
  sprintf(items[6], "Calibrate iTPMS");
  sprintf(items[7], "SAVE & EXIT");

  for (int i = 0; i < 8; i++) {
    int y = 58 + i * 30;
    if (i == menuCursor) {
      tft.fillRoundRect(6, y - 18, 228, 25, 4, mainColor);
      tft.setTextColor(COL_BG, mainColor);
    } else {
      tft.setTextColor(mainColor, COL_BG);
    }
    tft.setCursor(14, y);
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
  tripA = prefs.getFloat("tripA", 0.0);
  tripB = prefs.getFloat("tripB", 0.0);
  engineHours = prefs.getFloat("hours", 0.0);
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
      engineHours += (1.0 / 3600.0);
      float distKm = vehicleSpeed / 3600.0;
      tripA += distKm;
      tripB += distKm;
    }
  }

  if (millis() - lastDraw >= 250) {
    lastDraw = millis();
    bool full = (currentScreen != lastRenderedScreen);
    lastRenderedScreen = currentScreen;

    if (currentScreen == 0) drawMainScreen(full);
    else if (currentScreen == 1) drawTPMSScreen(full);
    else if (currentScreen == 2) drawDiagScreen(full);
    else if (currentScreen == 3) drawSetupScreen();
  }
}
