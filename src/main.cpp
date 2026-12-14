#include <Arduino.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <mcp_can.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Update.h>
#include "driver/twai.h"

#define HS_CAN_TX GPIO_NUM_21
#define HS_CAN_RX GPIO_NUM_22
#define LS_CAN_CS 5
#define LS_CAN_INT 27
#define BTN_PIN 13

#define OPEL_AMBER     0x053F
#define OPEL_DIM       0x0290
#define OPEL_GEAR_BG   0x9180
#define OPEL_BG        TFT_BLACK
#define OPEL_HEADLIGHT 0x07E0

TFT_eSPI tft = TFT_eSPI();
MCP_CAN CAN_LS(LS_CAN_CS);
WebServer server(80);

int coolantTemp = 93, outsideTemp = 18, engineRPM = 0, vehicleSpeed = 0, fuelLiters = 39;
float batteryVoltage = 13.8, tripKm = 37.2;
uint32_t odoKm = 248510;
bool doorFL = true, doorFR = false, doorRL = false, doorRR = false;
bool lightsOn = true, reverseGear = false, canConnected = false, otaMode = false;
int currentScreen = 0;
unsigned long btnDownTime = 0, lastDraw = 0, lastTripCalc = 0;
bool btnHandled = false;

void startWiFiOTA() {
  otaMode = true;
  WiFi.softAP("Zafira-BC", "12345678");
  tft.fillScreen(OPEL_BG);
  tft.drawRoundRect(8, 8, 224, 304, 8, OPEL_AMBER);
  tft.setTextColor(OPEL_AMBER, OPEL_BG);
  tft.drawCentreString("WIFI UPDATE", 120, 35, 4);
  tft.drawString("Wi-Fi: Zafira-BC", 20, 100, 2);
  tft.drawString("Pass:  12345678", 20, 130, 2);
  tft.drawString("IP: 192.168.4.1", 20, 175, 4);

  server.on("/", HTTP_GET, []() {
    server.send(200, "text/html",
      "<html><body style='background:#111;color:#ff9900;text-align:center;padding-top:40px;'>"
      "<h2>ZAFIRA B OTA UPDATE</h2><form method='POST' action='/update' enctype='multipart/form-data'>"
      "<input type='file' name='update' accept='.bin'><br><br>"
      "<input type='submit' value='UPDATE' style='padding:10px 25px;font-size:18px;'></form></body></html>");
  });
  server.on("/update", HTTP_POST, []() {
    server.send(200, "text/plain", Update.hasError() ? "FAIL" : "OK! REBOOT...");
    delay(1000); ESP.restart();
  }, []() {
    HTTPUpload& u = server.upload();
    if (u.status == UPLOAD_FILE_START) Update.begin(UPDATE_SIZE_UNKNOWN);
    else if (u.status == UPLOAD_FILE_WRITE) Update.write(u.buf, u.currentSize);
    else if (u.status == UPLOAD_FILE_END) Update.end(true);
  });
  server.begin();
}

void readCAN() {
  twai_message_t msg;
  while (twai_receive(&msg, 0) == ESP_OK) {
    canConnected = true;
    if (msg.identifier == 0x108 && msg.data_length_code >= 6) {
      engineRPM = ((msg.data[1] << 8) | msg.data[2]) / 4;
      vehicleSpeed = ((msg.data[4] << 8) | msg.data[5]) / 128;
    }
    if (msg.identifier == 0x145 && msg.data_length_code >= 4) coolantTemp = msg.data[3] - 40;
  }
  if (!digitalRead(LS_CAN_INT)) {
    long unsigned int id; unsigned char len = 0, buf[8];
    if (CAN_LS.readMsgBuf(&id, &len, buf) == CAN_OK) {
      if (!canConnected) { doorFL = false; canConnected = true; }
      if (id == 0x500 && len >= 2) batteryVoltage = buf[1] / 10.0;
      if (id == 0x375 && len >= 2) fuelLiters = buf[1] / 2;
      if (id == 0x230 && len >= 3) {
        doorFL = buf[1] & 1; doorFR = buf[1] & 2; doorRL = buf[1] & 4; doorRR = buf[1] & 8;
      }
      if (id == 0x305 && len >= 2) lightsOn = (buf[0] & 4) || (buf[0] & 8);
      if (id == 0x350 && len >= 2) reverseGear = buf[0] & 16;
      if (id == 0x683 && len >= 2) outsideTemp = (buf[1] / 2) - 40;
    }
  }
}

char getGearMT() {
  if (reverseGear) return 'R';
  if (vehicleSpeed < 3 || engineRPM < 600) return 'N';
  float r = (float)engineRPM / vehicleSpeed;
  return (r > 115) ? '1' : (r > 68) ? '2' : (r > 47) ? '3' : (r > 36) ? '4' : '5';
}

void drawCar(int cx, int cy) {
  uint16_t c = OPEL_AMBER;
  tft.fillRect(cx - 72, cy - 35, 36, 75, OPEL_BG);
  tft.fillRect(cx + 36, cy - 35, 36, 75, OPEL_BG);
  tft.drawLine(cx - 34, cy - 54, cx - 24, cy - 72, c);
  tft.drawLine(cx + 34, cy - 54, cx + 24, cy - 72, c);
  tft.drawLine(cx - 24, cy - 72, cx + 24, cy - 72, c);
  tft.drawLine(cx - 32, cy - 30, cx - 24, cy - 48, c);
  tft.drawLine(cx + 32, cy - 30, cx + 24, cy - 48, c);
  tft.drawLine(cx - 24, cy - 48, cx + 24, cy - 48, c);
  tft.drawLine(cx - 32, cy - 30, cx + 32, cy - 30, c);
  tft.drawFastVLine(cx - 34, cy - 54, 116, c);
  tft.drawFastVLine(cx + 34, cy - 54, 116, c);
  tft.drawFastVLine(cx - 25, cy - 30, 72, OPEL_DIM);
  tft.drawFastVLine(cx + 25, cy - 30, 72, OPEL_DIM);
  tft.drawLine(cx - 28, cy + 42, cx + 28, cy + 42, c);
  tft.drawLine(cx - 28, cy + 42, cx - 24, cy + 56, c);
  tft.drawLine(cx + 28, cy + 42, cx + 24, cy + 56, c);
  tft.drawLine(cx - 24, cy + 56, cx + 24, cy + 56, c);
  tft.drawLine(cx - 34, cy + 62, cx - 24, cy + 68, c);
  tft.drawLine(cx + 34, cy + 62, cx + 24, cy + 68, c);
  tft.drawLine(cx - 24, cy + 68, cx + 24, cy + 68, c);
  tft.fillTriangle(cx - 34, cy - 32, cx - 44, cy - 27, cx - 34, cy - 25, c);
  tft.fillTriangle(cx + 34, cy - 32, cx + 44, cy - 27, cx + 34, cy - 25, c);

  if (doorFL) { tft.fillRect(cx - 36, cy - 24, 5, 36, OPEL_BG); tft.drawLine(cx - 34, cy - 24, cx - 68, cy - 2, c); tft.drawLine(cx - 68, cy - 2, cx - 64, cy + 3, c); tft.drawLine(cx - 64, cy + 3, cx - 34, cy - 17, c); }
  if (doorFR) { tft.fillRect(cx + 32, cy - 24, 5, 36, OPEL_BG); tft.drawLine(cx + 34, cy - 24, cx + 68, cy - 2, c); tft.drawLine(cx + 68, cy - 2, cx + 64, cy + 3, c); tft.drawLine(cx + 64, cy + 3, cx + 34, cy - 17, c); }
  if (doorRL) { tft.fillRect(cx - 36, cy + 14, 5, 34, OPEL_BG); tft.drawLine(cx - 34, cy + 14, cx - 65, cy + 34, c); tft.drawLine(cx - 65, cy + 34, cx - 61, cy + 39, c); tft.drawLine(cx - 61, cy + 39, cx - 34, cy + 21, c); }
  if (doorRR) { tft.fillRect(cx + 32, cy + 14, 5, 34, OPEL_BG); tft.drawLine(cx + 34, cy + 14, cx + 65, cy + 34, c); tft.drawLine(cx + 65, cy + 34, cx + 61, cy + 39, c); tft.drawLine(cx + 61, cy + 39, cx + 34, cy + 21, c); }

  if (lightsOn) {
    tft.fillCircle(cx - 4, cy + 82, 6, OPEL_HEADLIGHT);
    tft.fillRect(cx - 4, cy + 76, 7, 13, OPEL_BG);
    tft.drawFastHLine(cx, cy + 78, 9, OPEL_HEADLIGHT);
    tft.drawFastHLine(cx, cy + 82, 9, OPEL_HEADLIGHT);
    tft.drawFastHLine(cx, cy + 86, 9, OPEL_HEADLIGHT);
  } else tft.fillRect(cx - 12, cy + 75, 24, 15, OPEL_BG);
}

void drawStatic() {
  tft.fillScreen(OPEL_BG);
  if (currentScreen == 0) {
    tft.drawFastHLine(12, 42, 216, OPEL_AMBER);
    tft.drawFastHLine(12, 242, 216, OPEL_AMBER);
    tft.drawCircle(213, 21, 7, OPEL_AMBER);
    tft.drawRect(14, 289, 18, 11, OPEL_AMBER);
    tft.fillRect(17, 286, 3, 3, OPEL_AMBER);
    tft.fillRect(26, 286, 3, 3, OPEL_AMBER);
    tft.fillRoundRect(206, 284, 11, 15, 2, OPEL_AMBER);
    tft.fillRect(208, 286, 7, 4, OPEL_BG);
    tft.fillRoundRect(102, 274, 36, 36, 4, OPEL_GEAR_BG);
    tft.drawRoundRect(102, 274, 36, 36, 4, OPEL_AMBER);
  } else {
    tft.setTextColor(OPEL_AMBER, OPEL_BG);
    tft.drawString("ENGINE TEMP:", 15, 15, 2);
    tft.drawFastHLine(12, 105, 216, OPEL_AMBER);
    tft.drawString("RPM / SPEED:", 15, 118, 2);
    tft.drawFastHLine(12, 230, 216, OPEL_AMBER);
  }
}

void updateUI() {
  char buf[20];
  if (currentScreen == 0) {
    uint16_t tc = (coolantTemp > 105) ? TFT_RED : OPEL_AMBER;
    tft.fillCircle(21, 27, 4, tc);
    tft.fillRect(20, 16, 3, 10, tc);
    tft.setTextColor(tc, OPEL_BG);
    sprintf(buf, "%d", coolantTemp);
    int w1 = tft.drawString(buf, 36, 11, 4);
    tft.fillRect(36 + w1, 11, 25, 26, OPEL_BG);
    tft.drawCircle(36 + w1 + 5, 15, 3, tc);

    tft.setTextColor(OPEL_AMBER, OPEL_BG);
    sprintf(buf, "%d", outsideTemp);
    int w2 = tft.drawString(buf, 162, 11, 4);
    tft.fillRect(162 + w2, 11, 18, 26, OPEL_BG);
    tft.drawCircle(162 + w2 + 4, 15, 3, OPEL_AMBER);

    drawCar(120, 142);

    tft.setTextColor(OPEL_AMBER, OPEL_BG);
    sprintf(buf, "%.1f  ", tripKm); tft.drawString(buf, 16, 250, 2);
    sprintf(buf, "%lu", odoKm); tft.drawRightString(buf, 222, 250, 2);
    sprintf(buf, "%.1f ", batteryVoltage); tft.drawString(buf, 37, 285, 2);

    tft.setTextColor(OPEL_AMBER, OPEL_GEAR_BG);
    char g[2] = {getGearMT(), '\0'};
    tft.drawCentreString(g, 120, 280, 4);

    tft.setTextColor(OPEL_AMBER, OPEL_BG);
    sprintf(buf, "%d", fuelLiters); tft.drawRightString(buf, 200, 285, 2);
  } else {
    tft.setTextColor((coolantTemp > 105) ? TFT_RED : OPEL_AMBER, OPEL_BG);
    sprintf(buf, "%d C  ", coolantTemp); tft.drawString(buf, 15, 42, 6);
    tft.setTextColor(OPEL_AMBER, OPEL_BG);
    sprintf(buf, "%d   ", engineRPM); tft.drawString(buf, 15, 145, 4);
    sprintf(buf, "%d km/h  ", vehicleSpeed); tft.drawString(buf, 15, 185, 4);
    sprintf(buf, "BAT: %.1fV  ", batteryVoltage); tft.drawString(buf, 15, 245, 2);
    sprintf(buf, "FUEL: %d L  ", fuelLiters); tft.drawString(buf, 15, 275, 2);
  }
}

void setup() {
  pinMode(BTN_PIN, INPUT_PULLUP);
  pinMode(LS_CAN_INT, INPUT);
  tft.init();
  tft.setRotation(2);
  tft.invertDisplay(true);

  twai_general_config_t gc = TWAI_GENERAL_CONFIG_DEFAULT(HS_CAN_TX, HS_CAN_RX, TWAI_MODE_LISTEN_ONLY);
  twai_timing_config_t tc = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t fc = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  if (twai_driver_install(&gc, &tc, &fc) == ESP_OK) twai_start();
  if (CAN_LS.begin(MCP_ANY, CAN_33K3BPS, MCP_8MHZ) == CAN_OK) CAN_LS.setMode(MCP_LISTENONLY);

  drawStatic();
  updateUI();
}

void loop() {
  if (otaMode) { server.handleClient(); return; }
  readCAN();
  if (millis() - lastTripCalc >= 1000) {
    lastTripCalc = millis();
    if (vehicleSpeed > 0) tripKm += (vehicleSpeed / 3600.0);
  }
  if (digitalRead(BTN_PIN) == LOW) {
    if (btnDownTime == 0) { btnDownTime = millis(); btnHandled = false; }
    else if (!btnHandled && millis() - btnDownTime > 3000) { btnHandled = true; startWiFiOTA(); }
  } else {
    if (btnDownTime > 0 && !btnHandled && millis() - btnDownTime > 50) {
      currentScreen = (currentScreen + 1) % 2;
      drawStatic(); updateUI();
    }
    btnDownTime = 0;
  }
  if (millis() - lastDraw >= 250) { lastDraw = millis(); updateUI(); }
}
