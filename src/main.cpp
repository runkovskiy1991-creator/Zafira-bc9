#include <Arduino.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <mcp_can.h>
#include "driver/twai.h"

#define HS_CAN_TX GPIO_NUM_21
#define HS_CAN_RX GPIO_NUM_22
#define LS_CAN_CS 5
#define LS_CAN_INT 27
#define BTN_PIN 13

#define OPEL_AMBER     0xFD20
#define OPEL_DIM       0x8200
#define OPEL_BG        TFT_BLACK
#define OPEL_HEADLIGHT 0x07E0

TFT_eSPI tft = TFT_eSPI();
MCP_CAN CAN_LS(LS_CAN_CS);

int coolantTemp = 93;
int outsideTemp = 18;
int engineRPM = 0;
int vehicleSpeed = 0;
float batteryVoltage = 13.8;
int fuelLiters = 39;
float tripKm = 37.2;
uint32_t odoKm = 248510;

bool doorFL = false;
bool doorFR = false;
bool doorRL = false;
bool doorRR = false;
bool lightsOn = true;
bool reverseGear = false;

int currentScreen = 0;
unsigned long lastBtnPress = 0;
unsigned long lastDraw = 0;
unsigned long lastTripCalc = 0;

void initHSCAN() {
  twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(HS_CAN_TX, HS_CAN_RX, TWAI_MODE_LISTEN_ONLY);
  twai_timing_config_t t_config = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

  if (twai_driver_install(&g_config, &t_config, &f_config) == ESP_OK) {
    twai_start();
  }
}

void initLSCAN() {
  if (CAN_LS.begin(MCP_ANY, CAN_33K3BPS, MCP_8MHZ) == CAN_OK) {
    CAN_LS.setMode(MCP_LISTENONLY);
  }
}

void readHSCAN() {
  twai_message_t message;
  while (twai_receive(&message, 0) == ESP_OK) {
    if (message.identifier == 0x108 && message.data_length_code >= 6) {
      engineRPM = ((message.data[1] << 8) | message.data[2]) / 4;
      vehicleSpeed = ((message.data[4] << 8) | message.data[5]) / 128;
    }
    if (message.identifier == 0x145 && message.data_length_code >= 4) {
      coolantTemp = message.data[3] - 40;
    }
  }
}

void readLSCAN() {
  if (!digitalRead(LS_CAN_INT)) {
    long unsigned int rxId;
    unsigned char len = 0;
    unsigned char rxBuf[8];
    if (CAN_LS.readMsgBuf(&rxId, &len, rxBuf) == CAN_OK) {
      if (rxId == 0x500 && len >= 2) {
        batteryVoltage = rxBuf[1] / 10.0;
      }
      if (rxId == 0x375 && len >= 2) {
        fuelLiters = rxBuf[1] / 2;
      }
      if (rxId == 0x230 && len >= 3) {
        doorFL = (rxBuf[1] & 0x01);
        doorFR = (rxBuf[1] & 0x02);
        doorRL = (rxBuf[1] & 0x04);
        doorRR = (rxBuf[1] & 0x08);
      }
      if (rxId == 0x305 && len >= 2) {
        lightsOn = (rxBuf[0] & 0x04) || (rxBuf[0] & 0x08);
      }
      if (rxId == 0x350 && len >= 2) {
        reverseGear = (rxBuf[0] & 0x10);
      }
      if (rxId == 0x683 && len >= 2) {
        outsideTemp = (rxBuf[1] / 2) - 40;
      }
    }
  }
}

char getGearMT() {
  if (reverseGear) return 'R';
  if (vehicleSpeed < 3 || engineRPM < 600) return 'N';
  float ratio = (float)engineRPM / (float)vehicleSpeed;
  if (ratio > 115) return '1';
  if (ratio > 68)  return '2';
  if (ratio > 47)  return '3';
  if (ratio > 36)  return '4';
  return '5';
}

void drawThermometer(int x, int y, uint16_t color) {
  tft.drawRoundRect(x + 3, y, 5, 13, 2, color);
  tft.fillCircle(x + 5, y + 14, 4, color);
  tft.fillRect(x + 4, y + 5, 3, 8, color);
  tft.drawFastHLine(x + 9, y + 3, 3, color);
  tft.drawFastHLine(x + 9, y + 7, 3, color);
}

void drawBatteryIcon(int x, int y, uint16_t color) {
  tft.drawRect(x, y + 3, 18, 11, color);
  tft.fillRect(x + 3, y, 3, 3, color);
  tft.fillRect(x + 12, y, 3, 3, color);
  tft.drawFastHLine(x + 3, y + 8, 4, color);
  tft.drawFastHLine(x + 11, y + 8, 4, color);
  tft.drawFastVLine(x + 13, y + 6, 5, color);
}

void drawFuelIcon(int x, int y, uint16_t color) {
  tft.fillRoundRect(x, y, 10, 14, 1, color);
  tft.fillRect(x + 2, y + 2, 6, 4, OPEL_BG);
  tft.drawLine(x + 10, y + 3, x + 13, y + 6, color);
  tft.drawFastVLine(x + 13, y + 6, 6, color);
  tft.drawFastHLine(x + 10, y + 12, 3, color);
}

void drawCarGraphic(int cx, int cy) {
  uint16_t c = OPEL_AMBER;
  // Очищаємо тільки зону дверей при їх закритті
  tft.fillRect(cx - 56, cy - 32, 29, 65, OPEL_BG);
  tft.fillRect(cx + 27, cy - 32, 29, 65, OPEL_BG);

  tft.drawLine(cx - 26, cy - 58, cx - 18, cy - 72, c);
  tft.drawLine(cx + 26, cy - 58, cx + 18, cy - 72, c);
  tft.drawLine(cx - 18, cy - 72, cx + 18, cy - 72, c);

  tft.drawLine(cx - 24, cy - 35, cx - 18, cy - 48, c);
  tft.drawLine(cx + 24, cy - 35, cx + 18, cy - 48, c);
  tft.drawLine(cx - 18, cy - 48, cx + 18, cy - 48, c);
  tft.drawLine(cx - 24, cy - 35, cx + 24, cy - 35, c);

  tft.drawFastVLine(cx - 26, cy - 58, 118, c);
  tft.drawFastVLine(cx + 26, cy - 58, 118, c);

  tft.drawLine(cx - 22, cy + 42, cx + 22, cy + 42, c);
  tft.drawLine(cx - 22, cy + 42, cx - 18, cy + 56, c);
  tft.drawLine(cx + 22, cy + 42, cx + 18, cy + 56, c);
  tft.drawLine(cx - 18, cy + 56, cx + 18, cy + 56, c);
  tft.drawLine(cx - 26, cy + 60, cx - 18, cy + 66, c);
  tft.drawLine(cx + 26, cy + 60, cx + 18, cy + 66, c);
  tft.drawLine(cx - 18, cy + 66, cx + 18, cy + 66, c);

  tft.fillTriangle(cx - 26, cy - 36, cx - 34, cy - 32, cx - 26, cy - 30, c);
  tft.fillTriangle(cx + 26, cy - 36, cx + 34, cy - 32, cx + 26, cy - 30, c);

  if (doorFL) {
    tft.fillRect(cx - 28, cy - 30, 4, 34, OPEL_BG);
    tft.drawLine(cx - 26, cy - 30, cx - 54, cy - 10, c);
    tft.drawLine(cx - 54, cy - 10, cx - 50, cy - 6, c);
    tft.drawLine(cx - 50, cy - 6, cx - 26, cy - 24, c);
  }
  if (doorFR) {
    tft.fillRect(cx + 25, cy - 30, 4, 34, OPEL_BG);
    tft.drawLine(cx + 26, cy - 30, cx + 54, cy - 10, c);
    tft.drawLine(cx + 54, cy - 10, cx + 50, cy - 6, c);
    tft.drawLine(cx + 50, cy - 6, cx + 26, cy - 24, c);
  }
  if (doorRL) {
    tft.fillRect(cx - 28, cy + 6, 4, 32, OPEL_BG);
    tft.drawLine(cx - 26, cy + 6, cx - 52, cy + 24, c);
    tft.drawLine(cx - 52, cy + 24, cx - 48, cy + 28, c);
    tft.drawLine(cx - 48, cy + 28, cx - 26, cy + 12, c);
  }
  if (doorRR) {
    tft.fillRect(cx + 25, cy + 6, 4, 32, OPEL_BG);
    tft.drawLine(cx + 26, cy + 6, cx + 52, cy + 24, c);
    tft.drawLine(cx + 52, cy + 24, cx + 48, cy + 28, c);
    tft.drawLine(cx + 48, cy + 28, cx + 26, cy + 12, c);
  }

  if (lightsOn) {
    tft.drawLine(cx - 16, cy - 75, cx - 24, cy - 88, OPEL_HEADLIGHT);
    tft.drawLine(cx - 12, cy - 75, cx - 12, cy - 88, OPEL_HEADLIGHT);
    tft.drawLine(cx + 16, cy - 75, cx + 24, cy - 88, OPEL_HEADLIGHT);
    tft.drawLine(cx + 12, cy - 75, cx + 12, cy - 88, OPEL_HEADLIGHT);

    tft.fillCircle(cx - 3, cy + 80, 5, OPEL_HEADLIGHT);
    tft.fillRect(cx - 3, cy + 75, 6, 11, OPEL_BG);
    tft.drawFastHLine(cx, cy + 77, 7, OPEL_HEADLIGHT);
    tft.drawFastHLine(cx, cy + 80, 7, OPEL_HEADLIGHT);
    tft.drawFastHLine(cx, cy + 83, 7, OPEL_HEADLIGHT);
  } else {
    tft.fillRect(cx - 25, cy - 89, 50, 15, OPEL_BG);
    tft.fillRect(cx - 10, cy + 73, 20, 15, OPEL_BG);
  }
}

void drawStaticLayout() {
  tft.fillScreen(OPEL_BG);
  if (currentScreen == 0) {
    tft.drawFastHLine(10, 44, 220, OPEL_AMBER);
    tft.drawFastHLine(10, 45, 220, OPEL_DIM);
    tft.drawFastHLine(10, 240, 220, OPEL_AMBER);
    tft.drawFastHLine(10, 241, 220, OPEL_DIM);
    drawBatteryIcon(14, 286, OPEL_AMBER);
    tft.drawRoundRect(102, 275, 36, 36, 4, OPEL_AMBER);
    tft.drawRoundRect(103, 276, 34, 34, 3, OPEL_AMBER);
    drawFuelIcon(198, 284, OPEL_AMBER);
  } else {
    tft.setTextColor(OPEL_AMBER, OPEL_BG);
    tft.setTextSize(2);
    tft.setCursor(15, 15);
    tft.print("ENGINE TEMP:");
    tft.drawFastHLine(10, 105, 220, OPEL_AMBER);
    tft.setCursor(15, 120);
    tft.print("RPM / SPEED:");
    tft.drawFastHLine(10, 230, 220, OPEL_AMBER);
  }
}

void updateScreenData() {
  if (currentScreen == 0) {
    uint16_t tempCol = (coolantTemp > 105) ? TFT_RED : OPEL_AMBER;
    drawThermometer(16, 14, tempCol);
    tft.setTextColor(tempCol, OPEL_BG);
    tft.setTextSize(3);
    tft.setCursor(36, 13);
    tft.printf("%d  ", coolantTemp);
    tft.drawCircle(95, 16, 3, tempCol);

    tft.setTextColor(OPEL_AMBER, OPEL_BG);
    tft.setTextSize(3);
    tft.setCursor(150, 13);
    tft.printf("%d  ", outsideTemp);
    tft.drawCircle(208, 16, 3, OPEL_AMBER);

    drawCarGraphic(120, 145);

    tft.setTextColor(OPEL_AMBER, OPEL_BG);
    tft.setTextSize(2);
    tft.setCursor(16, 250);
    tft.printf("%.1f  ", tripKm);

    tft.setCursor(135, 250);
    tft.printf("%lu", odoKm);

    tft.setCursor(37, 285);
    tft.printf("%.1f ", batteryVoltage);

    tft.setTextSize(3);
    tft.setCursor(112, 282);
    tft.print(getGearMT());

    tft.setTextSize(2);
    tft.setCursor(158, 285);
    tft.printf("%d ", fuelLiters);
  } else {
    uint16_t tCol = (coolantTemp > 105) ? TFT_RED : OPEL_AMBER;
    tft.setTextColor(tCol, OPEL_BG);
    tft.setTextSize(6);
    tft.setCursor(15, 42);
    tft.printf("%d C  ", coolantTemp);

    tft.setTextColor(OPEL_AMBER, OPEL_BG);
    tft.setTextSize(4);
    tft.setCursor(15, 145);
    tft.printf("%d   ", engineRPM);
    tft.setCursor(15, 185);
    tft.printf("%d km/h ", vehicleSpeed);

    tft.setTextSize(2);
    tft.setCursor(15, 245);
    tft.printf("BAT: %.1fV  ", batteryVoltage);
    tft.setCursor(15, 275);
    tft.printf("FUEL: %d L  ", fuelLiters);
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(BTN_PIN, INPUT_PULLUP);
  pinMode(LS_CAN_INT, INPUT);

  tft.init();
  tft.setRotation(0);
  tft.invertDisplay(true);

  initHSCAN();
  initLSCAN();
  drawStaticLayout();
  updateScreenData();
}

void loop() {
  readHSCAN();
  readLSCAN();

  if (millis() - lastTripCalc >= 1000) {
    lastTripCalc = millis();
    if (vehicleSpeed > 0) {
      tripKm += (vehicleSpeed / 3600.0);
    }
  }

  if (digitalRead(BTN_PIN) == LOW && (millis() - lastBtnPress > 300)) {
    lastBtnPress = millis();
    currentScreen = (currentScreen + 1) % 2;
    drawStaticLayout();
    updateScreenData();
  }

  if (millis() - lastDraw >= 250) {
    lastDraw = millis();
    updateScreenData();
  }
}
