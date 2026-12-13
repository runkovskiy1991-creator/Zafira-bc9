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

TFT_eSPI tft = TFT_eSPI();
MCP_CAN CAN_LS(LS_CAN_CS);

// Змінні даних авто
int coolantTemp = 0;
int engineRPM = 0;
int vehicleSpeed = 0;
float batteryVoltage = 0.0;
float instFuel = 0.0;
int fuelLevel = 0;

int currentScreen = 0;
const int totalScreens = 3;
unsigned long lastBtnPress = 0;
unsigned long lastDraw = 0;

void initHSCAN() {
  twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(HS_CAN_TX, HS_CAN_RX, TWAI_MODE_LISTEN_ONLY);
  twai_timing_config_t t_config = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

  if (twai_driver_install(&g_config, &t_config, &f_config) == ESP_OK) {
    twai_start();
  }
}

void initLSCAN() {
  // Кварц на модулі MCP2515 зазвичай 8 МГц (MCP_8MHZ), якщо 16 МГц - змініть на MCP_16MHZ
  if (CAN_LS.begin(MCP_ANY, CAN_33K3BPS, MCP_8MHZ) == CAN_OK) {
    CAN_LS.setMode(MCP_LISTENONLY);
  }
}

void readHSCAN() {
  twai_message_t message;
  while (twai_receive(&message, 0) == ESP_OK) {
    // ID 0x108: Оберти та швидкість (стандарт GM HS-CAN)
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
      // ID 0x375: Залишок палива в баку (літри)
      if (rxId == 0x375 && len >= 2) {
        fuelLevel = rxBuf[1] / 2;
      }
    }
  }
}

void drawUI() {
  tft.fillScreen(TFT_BLACK);
  
  // Верхня смуга (шапка)
  tft.fillRect(0, 0, 320, 32, TFT_NAVY);
  tft.setTextColor(TFT_WHITE, TFT_NAVY);
  tft.setTextSize(2);
  tft.setCursor(10, 8);
  tft.print("ZAFIRA B 1.6 MT");
  
  tft.setCursor(240, 8);
  tft.printf("%.1fV", batteryVoltage);

  if (currentScreen == 0) {
    // Екран 1: Головний (Температура ОР + Оберти + Швидкість)
    tft.setTextColor(TFT_CYAN, TFT_BLACK);
    tft.setTextSize(2);
    tft.setCursor(15, 50);
    tft.print("TEMP ENGINE:");

    // Колір температури залежно від нагріву
    uint16_t tempColor = TFT_GREEN;
    if (coolantTemp < 50) tempColor = TFT_SKYBLUE;
    else if (coolantTemp > 105) tempColor = TFT_RED;

    tft.setTextColor(tempColor, TFT_BLACK);
    tft.setTextSize(6);
    tft.setCursor(15, 78);
    tft.printf("%d C", coolantTemp);

    tft.drawFastHLine(10, 145, 300, TFT_DARKGREY);

    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.setTextSize(2);
    tft.setCursor(15, 160);
    tft.print("RPM:");
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setTextSize(3);
    tft.setCursor(15, 185);
    tft.printf("%d", engineRPM);

    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.setTextSize(2);
    tft.setCursor(175, 160);
    tft.print("SPEED:");
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setTextSize(3);
    tft.setCursor(175, 185);
    tft.printf("%d km/h", vehicleSpeed);
  } 
  else if (currentScreen == 1) {
    // Екран 2: Паливо та електрика
    tft.setTextColor(TFT_ORANGE, TFT_BLACK);
    tft.setTextSize(2);
    tft.setCursor(15, 55);
    tft.print("FUEL LEVEL:");
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setTextSize(5);
    tft.setCursor(15, 85);
    tft.printf("%d L", fuelLevel);

    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.setTextSize(2);
    tft.setCursor(15, 155);
    tft.print("BATTERY:");
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setTextSize(4);
    tft.setCursor(15, 185);
    tft.printf("%.1f V", batteryVoltage);
  }
  else if (currentScreen == 2) {
    // Екран 3: Діагностика CAN-шин
    tft.setTextColor(TFT_GREENYELLOW, TFT_BLACK);
    tft.setTextSize(2);
    tft.setCursor(15, 55);
    tft.print("CAN BUS MONITOR");
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setCursor(15, 95);
    tft.print("HS-CAN (500k): ACTIVE");
    tft.setCursor(15, 130);
    tft.print("LS-CAN (33.3k): ACTIVE");
    tft.setCursor(15, 175);
    tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
    tft.print("Press BTN (D13) to switch");
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(BTN_PIN, INPUT_PULLUP);
  pinMode(LS_CAN_INT, INPUT);

  tft.init();
  tft.setRotation(1); // Альбомна орієнтація (320x240)
  tft.fillScreen(TFT_BLACK);

  initHSCAN();
  initLSCAN();
  drawUI();
}

void loop() {
  readHSCAN();
  readLSCAN();

  // Обробка кнопки перемикання екранів (замикання D13 на GND)
  if (digitalRead(BTN_PIN) == LOW && (millis() - lastBtnPress > 300)) {
    lastBtnPress = millis();
    currentScreen = (currentScreen + 1) % totalScreens;
    drawUI();
  }

  // Оновлення даних на екрані кожні 250 мс
  if (millis() - lastDraw > 250) {
    lastDraw = millis();
    drawUI();
  }
}
