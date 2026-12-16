#include <Arduino.h>

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
}

void loop() {
  // H
  for (int i=0;i<4;i++){
    digitalWrite(LED_BUILTIN, LOW);
    delay(200);
    digitalWrite(LED_BUILTIN, HIGH);
    delay(200);
  }

  delay(400);

  // E
  digitalWrite(LED_BUILTIN, LOW);
  delay(200);
  digitalWrite(LED_BUILTIN, HIGH);

  delay(600);

  // LL
  for (int i=0;i<2;i++){
    for (int j=0;j<4;j++){
      if(j==1){
        digitalWrite(LED_BUILTIN, LOW);
        delay(600);
        digitalWrite(LED_BUILTIN, HIGH);
        delay(200);
      }
      else{
        digitalWrite(LED_BUILTIN, LOW);
        delay(200);
        digitalWrite(LED_BUILTIN, HIGH);
        delay(200);
      }
    delay(400);
    }
  }

    // O
  for (int i=0; i<3; i++){
    digitalWrite(LED_BUILTIN, LOW);
    delay(600);
    digitalWrite(LED_BUILTIN, HIGH);
    delay(200);
  }

  delay(1200);
}