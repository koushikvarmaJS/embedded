#include <Arduino.h>

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  pinMode(PIN_LED_RXL, OUTPUT);
  pinMode(PIN_LED_TXL, OUTPUT);
}

void loop() {
  // Blue 1
  digitalWrite(PIN_LED_RXL, LOW);
  delay(500);
  digitalWrite(PIN_LED_RXL, HIGH);

  // Yellow
  digitalWrite(LED_BUILTIN, LOW);
  delay(500);
  digitalWrite(LED_BUILTIN, HIGH);

  // Blue 2
  digitalWrite(PIN_LED_TXL, LOW);
  delay(500);
  digitalWrite(PIN_LED_TXL, HIGH);

  delay(500);
}