#include <Arduino.h>

int last_time = 0;
bool led_state = false;

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
}

void loop() {
  int current_time = millis();

  if(current_time - last_time >= 1000) {
    digitalWrite(LED_BUILTIN, led_state ? LOW : HIGH);
    led_state = !led_state;
    last_time = current_time;
  }
}
