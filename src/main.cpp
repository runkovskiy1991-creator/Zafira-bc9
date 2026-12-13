#include <Arduino.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <mcp_can.h>
#include "driver/twai.h"

// Піни CAN та кнопки
#define HS_CAN_TX GPIO_NUM_21
#define HS_CAN_RX GPIO_NUM_22
#define LS_CAN_CS 5
#define LS_CAN_INT 27
#define BTN_PIN 13

// Фірмові кольори Opel Zafira B
#define OPEL_AMBER   0xFD20  // Бурштиново-помаранчевий (штатна підсвітка)
#define OPEL_DIM     0x8200  // Тьмяний бурштиновий для рамок
#define OPEL_BG      TFT_BLACK
#define OPEL_HEADLIGHT 0x07E0 // Зелений індикатор фар

TFT_eSPI tft = TFT_eSPI();
TFT_eSprite spr = TFT_eSprite(&tft); // Буфер екрана для 100% плавності без мерехтіння
MCP_CAN CAN_LS(LS_CAN_CS);

// Дані автомобіля
int coolantTemp = 93;       // Температура двигуна
int outsideTemp = 18;       // Температура за бортом
int engineRPM = 0;          // Оберти двигуна
int vehicleSpeed = 0;       // Швидкість
float batteryVoltage = 13.8;// Напруга АКБ
int fuelLiters = 39;        // Залишок палива в літрах
float tripKm = 37.2;        // Добовий пробіг
uint32_t odoKm = 248510;    // Одометр

// Стан дверей та світла (читаються з LS-CAN)
bool doorFL = false; // Передні ліві (водій)
bool doorFR = false; // Передні праві
bool doorRL = false; // Задні ліві
bool doorRR = false; // Задні праві
bool lightsOn = true;// Габарити / ближнє світло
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
    // ID 0x108: Оберти та швидкість
    if (message.identifier == 0x108 && message.data_length_code >= 6) {
      engineRPM = ((message.data[1] << 8) | message.data[2]) / 4;
      vehicleSpeed = ((message.data[4] << 8) | message.data[5]) / 128;
    }
    // ID 0x145: Температура охолоджуючої рідини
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
      // ID 0x500: Напруга бортмережі
      if (rxId == 0x500 && len >= 2) {
        batteryVoltage = rxBuf[1] / 10.0;
      }
      // ID 0x375: Залишок палива (літри)
      if (rxId == 0x375 && len >= 2) {
        fuelLiters = rxBuf[1] / 2;
      }
      // ID 0x230: Стан дверей (Opel Zafira B / Astra H LS-CAN)
      if (rxId == 0x230 && len >= 3) {
        doorFL = (rxBuf[1] & 0x01);
        doorFR = (rxBuf[1] & 0x02);
        doorRL = (rxBuf[1] & 0x04);
        doorRR = (rxBuf[1] & 0x08);
      }
      // ID 0x305: Зовнішнє освітлення
      if (rxId == 0x305 && len >= 2) {
        lightsOn = (rxBuf[0] & 0x04) || (rxBuf[0] & 0x08);
      }
      // ID 0x350: Задня передача
      if (rxId == 0x350 && len >= 2) {
        reverseGear = (rxBuf[0] & 0x10);
      }
      // ID 0x683: Зовнішня температура
      if (rxId == 0x683 && len >= 2) {
        outsideTemp = (rxBuf[1] / 2) - 40;
      }
    }
  }
}

// Розрахунок передачі для МКПП (Zafira B 1.6 F17)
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

// Малювання іконки термометра
void drawThermometer(int x, int y, uint16_t color) {
  spr.drawRoundRect(x + 3, y, 5, 13, 2, color);
  spr.fillCircle(x + 5, y + 14, 4, color);
  spr.fillRect(x + 4, y + 5, 3, 8, color);
  spr.drawFastHLine(x + 9, y + 3, 3, color);
  spr.drawFastHLine(x + 9, y + 7, 3, color);
}

// Малювання іконки акумулятора
void drawBatteryIcon(int x, int y, uint16_t color) {
  spr.drawRect(x, y + 3, 18, 11, color);
  spr.fillRect(x + 3, y, 3, 3, color);
  spr.fillRect(x + 12, y, 3, 3, color);
  spr.drawFastHLine(x + 3, y + 8, 4, color);
  spr.drawFastHLine(x + 11, y + 8, 4, color);
  spr.drawFastVLine(x + 13, y + 6, 5, color);
}

// Малювання іконки бензоколонки
void drawFuelIcon(int x, int y, uint16_t color) {
  spr.fillRoundRect(x, y, 10, 14, 1, color);
  spr.fillRect(x + 2, y + 2, 6, 4, OPEL_BG);
  spr.drawLine(x + 10, y + 3, x + 13, y + 6, color);
  spr.drawFastVLine(x + 13, y + 6, 6, color);
  spr.drawFastHLine(x + 10, y + 12, 3, color);
}

// Малювання силуету авто зверху (як на фото з Drive2)
void drawCarGraphic(int cx, int cy) {
  uint16_t c = OPEL_AMBER;

  // Передня частина (капот і бампер)
  spr.drawLine(cx - 26, cy - 58, cx - 18, cy - 72, c);
  spr.drawLine(cx + 26, cy - 58, cx + 18, cy - 72, c);
  spr.drawLine(cx - 18, cy - 72, cx + 18, cy - 72, c);
  
  // Лобове скло
  spr.drawLine(cx - 24, cy - 35, cx - 18, cy - 48, c);
  spr.drawLine(cx + 24, cy - 35, cx + 18, cy - 48, c);
  spr.drawLine(cx - 18, cy - 48, cx + 18, cy - 48, c);
  spr.drawLine(cx - 24, cy - 35, cx + 24, cy - 35, c);

  // Дах і боковини
  spr.drawFastVLine(cx - 26, cy - 58, 118, c);
  spr.drawFastVLine(cx + 26, cy - 58, 118, c);

  // Заднє скло і багажник
  spr.drawLine(cx - 22, cy + 42, cx + 22, cy + 42, c);
  spr.drawLine(cx - 22, cy + 42, cx - 18, cy + 56, c);
  spr.drawLine(cx + 22, cy + 42, cx + 18, cy + 56, c);
  spr.drawLine(cx - 18, cy + 56, cx + 18, cy + 56, c);
  spr.drawLine(cx - 26, cy + 60, cx - 18, cy + 66, c);
  spr.drawLine(cx + 26, cy + 60, cx + 18, cy + 66, c);
  spr.drawLine(cx - 18, cy + 66, cx + 18, cy + 66, c);

  // Дзеркала
  spr.fillTriangle(cx - 26, cy - 36, cx - 34, cy - 32, cx - 26, cy - 30, c);
  spr.fillTriangle(cx + 26, cy - 36, cx + 34, cy - 32, cx + 26, cy - 30, c);

  // Передні ліві двері (водій)
  if (doorFL) {
    spr.fillRect(cx - 28, cy - 30, 4, 34, OPEL_BG); // Стираємо закриту лінію
    spr.drawLine(cx - 26, cy - 30, cx - 54, cy - 10, c);
    spr.drawLine(cx - 54, cy - 10, cx - 50, cy - 6, c);
    spr.drawLine(cx - 50, cy - 6, cx - 26, cy - 24, c);
  }

  // Передні праві двері
  if (doorFR) {
    spr.fillRect(cx + 25, cy - 30, 4, 34, OPEL_BG);
    spr.drawLine(cx + 26, cy - 30, cx + 54, cy - 10, c);
    spr.drawLine(cx + 54, cy - 10, cx + 50, cy - 6, c);
    spr.drawLine(cx + 50, cy - 6, cx + 26, cy - 24, c);
  }

  // Задні ліві двері
  if (doorRL) {
    spr.fillRect(cx - 28, cy + 6, 4, 32, OPEL_BG);
    spr.drawLine(cx - 26, cy + 6, cx - 52, cy + 24, c);
    spr.drawLine(cx - 52, cy + 24, cx - 48, cy + 28, c);
    spr.drawLine(cx - 48, cy + 28, cx - 26, cy + 12, c);
  }

  // Задні праві двері
  if (doorRR) {
    spr.fillRect(cx + 25, cy + 6, 4, 32, OPEL_BG);
    spr.drawLine(cx + 26, cy + 6, cx + 52, cy + 24, c);
    spr.drawLine(cx + 52, cy + 24, cx + 48, cy + 28, c);
    spr.drawLine(cx + 48, cy + 28, cx + 26, cy + 12, c);
  }

  // Зелені промені фар спереду
  if (lightsOn) {
    spr.drawLine(cx - 16, cy - 75, cx - 24, cy - 88, OPEL_HEADLIGHT);
    spr.drawLine(cx - 12, cy - 75, cx - 12, cy - 88, OPEL_HEADLIGHT);
    spr.drawLine(cx + 16, cy - 75, cx + 24, cy - 88, OPEL_HEADLIGHT);
    spr.drawLine(cx + 12, cy - 75, cx + 12, cy - 88, OPEL_HEADLIGHT);
    
    // Маленька зелена піктограма фар під авто
    spr.fillCircle(cx - 3, cy + 80, 5, OPEL_HEADLIGHT);
    spr.fillRect(cx - 3, cy + 75, 6, 11, OPEL_BG);
    spr.drawFastHLine(cx, cy + 77, 7, OPEL_HEADLIGHT);
    spr.drawFastHLine(cx, cy + 80, 7, OPEL_HEADLIGHT);
    spr.drawFastHLine(cx, cy + 83, 7, OPEL_HEADLIGHT);
  }
}

void renderFrame() {
  spr.fillSprite(OPEL_BG);

  if (currentScreen == 0) {
    // --- ВЕРХНІЙ БЛОК (Температура двигуна і вулиці) ---
    uint16_t tempCol = (coolantTemp > 105) ? TFT_RED : OPEL_AMBER;
    drawThermometer(16, 14, tempCol);
    spr.setTextColor(tempCol, OPEL_BG);
    spr.setTextSize(3);
    spr.setCursor(36, 13);
    spr.printf("%d", coolantTemp);
    spr.drawCircle(spr.getCursorX() + 4, 16, 3, tempCol);

    // Права температура (зовнішня)
    spr.setTextColor(OPEL_AMBER, OPEL_BG);
    spr.setTextSize(3);
    spr.setCursor(150, 13);
    spr.printf("%d", outsideTemp);
    spr.drawCircle(spr.getCursorX() + 4, 16, 3, OPEL_AMBER);

    // Верхня роздільна лінія
    spr.drawFastHLine(10, 44, 220, OPEL_AMBER);
    spr.drawFastHLine(10, 45, 220, OPEL_DIM);

    // --- ЦЕНТРАЛЬНА ЗОНА (Автомобіль) ---
    drawCarGraphic(120, 145);

    // Нижня роздільна лінія
    spr.drawFastHLine(10, 240, 220, OPEL_AMBER);
    spr.drawFastHLine(10, 241, 220, OPEL_DIM);

    // --- НИЖНІЙ БЛОК (Пробіг, Вольтаж, Передача, Паливо) ---
    spr.setTextColor(OPEL_AMBER, OPEL_BG);
    spr.setTextSize(2);
    spr.setCursor(16, 250);
    spr.printf("%.1f", tripKm);

    spr.setCursor(135, 250);
    spr.printf("%lu", odoKm);

    // Нижній рядок: Акумулятор
    drawBatteryIcon(14, 286, OPEL_AMBER);
    spr.setTextSize(2);
    spr.setCursor(37, 285);
    spr.printf("%.1f", batteryVoltage);

    // Центральний квадрат індикатора передачі
    spr.drawRoundRect(102, 275, 36, 36, 4, OPEL_AMBER);
    spr.drawRoundRect(103, 276, 34, 34, 3, OPEL_AMBER);
    spr.setTextSize(3);
    spr.setCursor(112, 282);
    spr.print(getGearMT());

    // Нижній рядок: Паливо (літри)
    spr.setTextSize(2);
    spr.setCursor(158, 285);
    spr.printf("%d", fuelLiters);
    drawFuelIcon(198, 284, OPEL_AMBER);
  } 
  else {
    // --- ДРУГИЙ ЕКРАН (Великі показники в стилі Opel Amber) ---
    spr.setTextColor(OPEL_AMBER, OPEL_BG);
    spr.setTextSize(2);
    spr.setCursor(15, 15);
    spr.print("ENGINE TEMP:");
    
    uint16_t tCol = (coolantTemp > 105) ? TFT_RED : OPEL_AMBER;
