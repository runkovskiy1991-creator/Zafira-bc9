#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <mcp_can.h>
#include "driver/twai.h"

TFT_eSPI tft = TFT_eSPI();

// Піни CAN-шини
#define HS_CAN_TX GPIO_NUM_21
#define HS_CAN_RX GPIO_NUM_22
const int MCP_CS_PIN = 5;
MCP_CAN LS_CAN(MCP_CS_PIN);
bool lsCanReady = false;

// Кольори (янтарний та чорний)
#define COL_BG    0x0000
#define COL_AMBER 0xFBE0
#define COL_RED   0xF800

// Показники (початкові значення для перевірки на столі)
int coolantTemp = 93;
float batteryVolt = 13.8;
int vehicleSpeed = 0;
long totalOdo = 426876;
float tripOdo = 37.2;

unsigned long lastDraw = 0;
unsigned long lastTripCalc = 0;

// Міні-іконка термометра (лівий верхній кут)
void drawThermometerIcon(int x, int y, uint16_t col) {
  tft.drawRoundRect(x + 3, y, 5, 13, 2, col);
  tft.fillCircle(x + 5, y + 14, 4, col);
  tft.fillRect(x + 4, y + 5, 3, 9, col);
  tft.drawFastHLine(x + 9, y + 2, 3, col);
  tft.drawFastHLine(x + 9, y + 6, 3, col);
  tft.drawFastHLine(x + 9, y + 10, 3, col);
}

// Міні-іконка акумулятора (правий верхній кут)
void drawBatteryIcon(int x, int y, uint16_t col) {
  tft.drawRect(x, y + 3, 20, 12, col);
  tft.fillRect(x + 3, y, 4, 3, col);
  tft.fillRect(x + 13, y, 4, 3, col);
  tft.drawFastHLine(x + 12, y + 8, 5, col);
  tft.drawFastVLine(x + 14, y + 6, 5, col);
  tft.drawFastHLine(x + 3, y + 8, 4, col);
}

// Читання швидкості та температури ОЖ з HS-CAN (500 кбіт/с)
void readHSCAN() {
  twai_message_t msg;
  while (twai_receive(&msg, 0) == ESP_OK) {
    if (msg.identifier == 0x108) {
      vehicleSpeed = ((msg.data[4] << 8) | msg.data[5]) / 128;
    } else if (msg.identifier == 0x145) {
      coolantTemp = msg.data[1] - 40;
    }
  }
}

// Читання напруги АКБ та пробігу з LS-CAN (33.3 кбіт/с)
void readLSCAN() {
  if (!lsCanReady) return;
  long unsigned int rxId;
  unsigned char len = 0;
  unsigned char buf[8];

  while (LS_CAN.checkReceive() == CAN_MSGAVAIL) {
    LS_CAN.readMsgBuf(&rxId, &len, buf);
    if (rxId == 0x175) {
      batteryVolt = buf[1] / 10.0;
    } else if (rxId == 0x510) {
      totalOdo = ((long)buf[1] << 16) | ((long)buf[2] << 8) | buf[3];
    }
  }
}

// Малювання статичної розмітки екрана
void drawStaticLayout() {
  tft.fillScreen(COL_BG);
  // Верхній та нижній горизонтальні розділювачі як на фото
  tft.drawFastHLine(16, 44, 208, COL_AMBER);
  tft.drawFastHLine(16, 244, 208, COL_AMBER);

  // Підпис одиниць швидкості під центральною цифрою
  tft.setTextDatum(MC_DATUM);
  tft.setFreeFont(&FreeSansBold9pt7b);
  tft.setTextColor(COL_AMBER, COL_BG);
  tft.drawString("km/h", 120, 182);
  tft.setTextDatum(TL_DATUM);
}

// Оновлення числових показників без мерехтіння
void updateValues() {
  // 1. Лівий верхній кут: Температура ОЖ
  uint16_t tempCol = (coolantTemp >= 112) ? COL_RED : COL_AMBER;
  drawThermometerIcon(18, 13, tempCol);
  tft.setFreeFont(&FreeSansBold12pt7b);
  tft.setTextColor(tempCol, COL_BG);
  tft.setTextPadding(55);
  tft.setCursor(38, 30);
  tft.printf("%d", coolantTemp);

  // 2. Правий верхній кут: Заряд АКБ
  uint16_t voltCol = (batteryVolt > 5.0 && (batteryVolt < 12.2 || batteryVolt > 15.2)) ? COL_RED : COL_AMBER;
  tft.setTextColor(voltCol, COL_BG);
  tft.setTextPadding(60);
  tft.setCursor(138, 30);
  tft.printf("%.1f", batteryVolt);
  drawBatteryIcon(198, 14, voltCol);

  // 3. По центру: Велика швидкість авто
  tft.setTextDatum(MC_DATUM);
  tft.setFreeFont(&FreeSansBold24pt7b);
  tft.setTextColor(COL_AMBER, COL_BG);
  tft.setTextPadding(180);
  char spdBuf[8];
  sprintf(spdBuf, "%d", vehicleSpeed);
  tft.drawString(spdBuf, 120, 132);
  tft.setTextDatum(TL_DATUM);

  // 4. Внизу: Показники одометра (добовий ліворуч, загальний праворуч)
  tft.setFreeFont(&FreeSansBold12pt7b);
  tft.setTextColor(COL_AMBER, COL_BG);

  tft.setTextPadding(85);
  tft.setCursor(18, 282);
  tft.printf("%.1f", tripOdo);

  tft.setTextPadding(105);
  tft.setCursor(128, 282);
  tft.printf("%06ld", totalOdo);

  tft.setTextPadding(0);
}

void setup() {
  Serial.begin(115200);

  tft.init();
  tft.setRotation(2);
  drawStaticLayout();
  updateValues();

  // Запуск HS-CAN (500 kbps)
  twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(HS_CAN_TX, HS_CAN_RX, TWAI_MODE_NORMAL);
  twai_timing_config_t t_config = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  if (twai_driver_install(&g_config, &t_config, &f_config) == ESP_OK) {
    twai_start();
  }

  // Запуск LS-CAN (33.3 kbps)
  if (LS_CAN.begin(MCP_ANY, CAN_33K3BPS, MCP_8MHZ) == CAN_OK) {
    LS_CAN.setMode(MCP_NORMAL);
    lsCanReady = true;
  }
}

void loop() {
  readHSCAN();
  readLSCAN();

  // Підрахунок добового пробігу під час руху
  if (millis() - lastTripCalc >= 1000) {
    lastTripCalc = millis();
    if (vehicleSpeed > 0) {
      tripOdo += (vehicleSpeed / 3600.0);
    }
  }

  // Оновлення екрана 5 разів на секунду
  if (millis() - lastDraw >= 200) {
    lastDraw = millis();
    updateValues();
  }
}
