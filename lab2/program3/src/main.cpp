#include <Arduino.h>

int delayTime = 0;
int prevTime = 0;
bool ledState = false;

void setup() {
  Serial.begin(115200);
  while(!Serial);
  Serial.println("Light is off");
  Serial.println("Enter the blinkling speed 0-9\n");
  pinMode(LED_BUILTIN, OUTPUT);
}

void loop() {
  if(Serial.available() > 0){
    String speedStr = Serial.readStringUntil('\n');
    speedStr.trim();
    int speed = speedStr.toInt();
    int newDelayTime = speed * 100;
    if(newDelayTime == 0){
      Serial.println("Light is off");
      delayTime = 0;
    }
    else if(delayTime != newDelayTime){
      delayTime = newDelayTime;
      Serial.print("Blinking speed set to: <");
      Serial.print(speed);
      Serial.print("> ms\n");
    }
  }
  if(delayTime > 0){
    int currentTime = millis();
    if(currentTime - prevTime >= delayTime){
      prevTime = currentTime;
      ledState = !ledState;
      digitalWrite(LED_BUILTIN, ledState ? LOW : HIGH);
    }
  } else{
    digitalWrite(LED_BUILTIN, HIGH);
    ledState = false;
  }
}
