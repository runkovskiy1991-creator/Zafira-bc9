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

// Кольори з урахуванням BGR-порядку вашого дисплея GMT024-08:
// 0x053F = справжній теплий бурштиново-помаранчевий (Opel Amber)
// 0x0290 = тьмяний бурштиновий для рамок
// 0xC200 = темно-синій фон квадрата передачі (як на фото)
#define OPEL_AMBER     0x053F
#define OPEL_DIM       0x0290
#define OPEL_GEAR_BG   0x9180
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

bool doorFL = true;  // Для тесту на столі водійські двері показані відкритими (як на фото)
bool doorFR = false;
bool doorRL = false;
bool doorRR = false;
bool lightsOn = true;
bool reverseGear = false;
bool canConnected = false;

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
    canConnected = true;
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
      if (!canConnected) {
        doorFL = false; // Вимикаємо демо-двері, коли підключились до реальної шини авто
        canConnected = true;
      }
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

// Іконка температури ОЖ (зліва вгорі)
void drawThermometer(int x, int y, uint16_t color) {
  tft.drawRoundRect(x + 3, y, 5, 13, 2, color);
  tft.fillCircle(x + 5, y + 14, 4, color);
  tft.fillRect(x + 4, y + 5, 3, 8, color);
  tft.drawFastHLine(x + 9, y + 3, 4, color);
  tft.drawFastHLine(x + 9, y + 7, 4, color);
}

// Іконка зовнішньої температури / сніжинки (справа вгорі)
void drawTempRightIcon(int x, int y, uint16_t color) {
  tft.drawCircle(x + 7, y + 8, 7, color);
  tft.drawFastVLine(x + 7, y + 3, 10, color);
  tft.drawFastHLine(x + 2, y + 8, 10, color);
  tft.drawLine(x + 4, y + 5, x + 10, y + 11, color);
  tft.drawLine(x + 10, y + 5, x + 4, y + 11, color);
}

// Іконка акумулятора
void drawBatteryIcon(int x, int y, uint16_t color) {
  tft.drawRect(x, y + 3, 18, 11, color);
  tft.fillRect(x + 3, y, 3, 3, color);
  tft.fillRect(x + 12, y, 3, 3, color);
  tft.drawFastHLine(x + 3, y + 8, 4, color);
  tft.drawFastHLine(x + 11, y + 8, 4, color);
  tft.drawFastVLine(x + 13, y + 6, 5, color);
}

// Іконка бензоколонки
void drawFuelIcon(int x, int y, uint16_t color) {
  tft.fillRoundRect(x, y, 11, 15, 2, color);
  tft.fillRect(x + 2, y + 2, 7, 4, OPEL_BG);
  tft.drawLine(x + 11, y + 3, x + 14, y + 6, color);
  tft.drawFastVLine(x + 14, y + 6, 7, color);
  tft.drawFastHLine(x + 11, y + 13, 3, color);
}

// Малювання широкого силуету автомобіля як на фото з Drive2
void drawCarGraphic(int cx, int cy) {
  uint16_t c = OPEL_AMBER;

  // Очищення зони дверей
  tft.fillRect(cx - 72, cy - 35, 36, 75, OPEL_BG);
  tft.fillRect(cx + 36, cy - 35, 36, 75, OPEL_BG);

  // Капот і передній бампер (ширший та плавніший кузов)
  tft.drawLine(cx - 34, cy - 54, cx - 24, cy - 72, c);
  tft.drawLine(cx + 34, cy - 54, cx + 24, cy - 72, c);
  tft.drawLine(cx - 24, cy - 72, cx + 24, cy - 72, c);
  tft.drawLine(cx - 20, cy - 68, cx + 20, cy - 68, OPEL_DIM);

  // Лобове скло
  tft.drawLine(cx - 32, cy - 30, cx - 24, cy - 48, c);
  tft.drawLine(cx + 32, cy - 30, cx + 24, cy - 48, c);
  tft.drawLine(cx - 24, cy - 48, cx + 24, cy - 48, c);
  tft.drawLine(cx - 32, cy - 30, cx + 32, cy - 30, c);

  // Боковини кузова
  tft.drawFastVLine(cx - 34, cy - 54, 116, c);
  tft.drawFastVLine(cx + 34, cy - 54, 116, c);

  // Стійки даху та поздовжні лінії
  tft.drawFastVLine(cx - 25, cy - 30, 72, OPEL_DIM);
  tft.drawFastVLine(cx + 25, cy - 30, 72, OPEL_DIM);

  // Заднє скло і кришка багажника Zafira
  tft.drawLine(cx - 28, cy + 42, cx + 28, cy + 42, c);
  tft.drawLine(cx - 28, cy + 42, cx - 24, cy + 56, c);
  tft.drawLine(cx + 28, cy + 42, cx + 24, cy + 56, c);
  tft.drawLine(cx - 24, cy + 56, cx + 24, cy + 56, c);
  tft.drawLine(cx - 34, cy + 62, cx - 24, cy + 68, c);
  tft.drawLine(cx + 34, cy + 62, cx + 24, cy + 68, c);
  tft.drawLine(cx - 24, cy + 68, cx + 24, cy + 68, c);

  // Дзеркала заднього виду
  tft.fillTriangle(cx - 34, cy - 32, cx - 44, cy - 27, cx - 34, cy - 25, c);
  tft.fillTriangle(cx + 34, cy - 32, cx + 44, cy - 27, cx + 34, cy - 25, c);

  // Передні ліві двері (водій) - відкриті під кутом як на фото
  if (doorFL) {
    tft.fillRect(cx - 36, cy - 24, 5, 36, OPEL_BG);
    tft.drawLine(cx - 34, cy - 24, cx - 68, cy - 2, c);
    tft.drawLine(cx - 68, cy - 2, cx - 64, cy + 3, c);
    tft.drawLine(cx - 64, cy + 3, cx - 34, cy - 17, c);
  }
  // Передні праві двері
  if (doorFR) {
    tft.fillRect(cx + 32, cy - 24, 5, 36, OPEL_BG);
    tft.drawLine(cx + 34, cy - 24, cx + 68, cy - 2, c);
    tft.drawLine(cx + 68, cy - 2, cx + 64, cy + 3, c);
    tft.drawLine(cx + 64, cy + 3, cx + 34, cy - 17, c);
  }
  // Задні ліві двері
  if (doorRL) {
    tft.fillRect(cx - 36, cy + 14, 5, 34, OPEL_BG);
    tft.drawLine(cx - 34, cy + 14, cx - 65, cy + 34, c);
    tft.drawLine(cx - 65, cy + 34, cx - 61, cy + 39, c);
    tft.drawLine(cx - 61, cy + 39, cx - 34, cy + 21, c);
  }
  // Задні праві двері
  if (doorRR) {
    tft.fillRect(cx + 32, cy + 14, 5, 34, OPEL_BG);
    tft.drawLine(cx + 34, cy + 14, cx + 65, cy + 34, c);
    tft.drawLine(cx + 65, cy + 34, cx + 61, cy + 39, c);
    tft.drawLine(cx + 61, cy + 39, cx + 34, cy + 21, c);
  }

  // Зелена піктограма світла під авто (як на фото з Drive2)
  if (lightsOn) {
    tft.fillCircle(cx - 4, cy + 82, 6, OPEL_HEADLIGHT);
    tft.fillRect(cx - 4, cy + 76, 7, 13, OPEL_BG);
    tft.drawFastHLine(cx, cy + 78, 9, OPEL_HEADLIGHT);
    tft.drawFastHLine(cx, cy + 82, 9, OPEL_HEADLIGHT);
    tft.drawFastHLine(cx, cy + 86, 9, OPEL_HEADLIGHT);
  } else {
    tft.fillRect(cx - 12, cy + 75, 24, 15, OPEL_BG);
  }
}

void drawStaticLayout() {
  tft.fillScreen(OPEL_BG);
  if (currentScreen == 0) {
    // Верхня роздільна лінія
    tft.drawFastHLine(12, 42, 216, OPEL_AMBER);
    tft.drawFastHLine(12, 43, 216, OPEL_DIM);

    // Нижня роздільна лінія
    tft.drawFastHLine(12, 242, 216, OPEL_AMBER);
    tft.drawFastHLine(12, 243, 216, OPEL_DIM);

    // Іконки верхнього та нижнього блоків
    drawTempRightIcon(206, 13, OPEL_AMBER);
    drawBatteryIcon(14, 286, OPEL_AMBER);
    drawFuelIcon(206, 284, OPEL_AMBER);

    // Центральний квадрат індикатора передачі з синьою підсвіткою всередині
    tft.fillRoundRect(102, 274, 36, 36, 4, OPEL_GEAR_BG);
    tft.drawRoundRect(102, 274, 36, 36, 4, OPEL_AMBER);
    tft.drawRoundRect(103, 275, 34, 34, 3, OPEL_AMBER);
  } else {
    tft.setTextColor(OPEL_AMBER, OPEL_BG);
    tft.drawString("ENGINE TEMP:", 15, 15, 2);
    tft.drawFastHLine(12, 105, 216, OPEL_AMBER);
    tft.drawString("RPM / SPEED:", 15, 118, 2);
    tft.drawFastHLine(12, 230, 216, OPEL_AMBER);
  }
}

void updateScreenData() {
  if (currentScreen == 0) {
    uint16_t tempCol = (coolantTemp > 105) ? TFT_RED : OPEL_AMBER;
    drawThermometer(16, 13, tempCol);
    
    // Охайний шрифт Font 4 (висота 26 пікселів) для температур зверху
    tft.setTextColor(tempCol, OPEL_BG);
    char buf[16];
    sprintf(buf, "%d", coolantTemp);
    int w1 = tft.drawString(buf, 36, 11, 4);
    tft.fillRect(36 + w1, 11, 25, 26, OPEL_BG);
    tft.drawCircle(36 + w1 + 5, 15, 3, tempCol);

    tft.setTextColor(OPEL_AMBER, OPEL_BG);
    sprintf(buf, "%d", outsideTemp);
    int w2 = tft.drawString(buf, 162, 11, 4);
    tft.fillRect(162 + w2, 11, 18, 26, OPEL_BG);
    tft.drawCircle(162 + w2 + 4, 15, 3, OPEL_AMBER);

    // Силует автомобіля по центру
    drawCarGraphic(120, 142);

    // Рядок пробігів (акуратний Font 2)
    tft.setTextColor(OPEL_AMBER, OPEL_BG);
    sprintf(buf, "%.1f  ", tripKm);
    tft.drawString(buf, 16, 250, 2);

    sprintf(buf, "%lu", odoKm);
    tft.drawRightString(buf, 222, 250, 2);

    // Вольтаж АКБ (Font 2)
