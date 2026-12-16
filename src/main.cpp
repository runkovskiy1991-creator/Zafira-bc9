#include <Arduino.h>
#include <TFT_eSPI.h>

TFT_eSPI tft = TFT_eSPI();
const int BL_PIN = 32;
const int PIN_CTX = 21;
const int PIN_CRX = 22;

volatile unsigned long pulseCount = 0;

void IRAM_ATTR onCrxEdge() {
  pulseCount++;
}

void setup() {
  pinMode(BL_PIN, OUTPUT);
  digitalWrite(BL_PIN, LOW);
  ledcSetup(0, 5000, 8);
  ledcAttachPin(BL_PIN, 0);
  ledcWrite(0, 255);

  tft.init();
  tft.setRotation(2);
  tft.fillScreen(0x0000);

  // Тримаємо CTX у високому рівні (рецесивний стан, щоб не блокувати шину)
  pinMode(PIN_CTX, OUTPUT);
  digitalWrite(PIN_CTX, HIGH);

  // Вішаємо лічильник імпульсів прямо на вхід CRX (GPIO 22)
  pinMode(PIN_CRX, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_CRX), onCrxEdge, CHANGE);
}

unsigned long lastDraw = 0;

void loop() {
  if (millis() - lastDraw >= 250) {
    lastDraw = millis();
    int state22 = digitalRead(PIN_CRX);

    tft.setTextFont(1);
    tft.setTextSize(1);
    tft.setTextColor(0x07E0, 0x0000);
    tft.setCursor(8, 16);
    tft.printf("GPIO 22 LEVEL: %d        ", state22);

    tft.setCursor(8, 36);
    tft.setTextColor(pulseCount > 0 ? 0x07E0 : 0xF800, 0x0000);
    tft.printf("PIN22 PULSES: %lu        ", pulseCount);
  }
}
