#include <Arduino.h>

const int sensorPin = A0; 

void setup() {
  Serial.begin(115200);
  while (!Serial);      
}

void loop() {
  int adcValue = analogRead(sensorPin);         
  int angle = map(adcValue, 0, 1023, 0, 300);   
  
  Serial.print(angle);
  Serial.println(" degrees");

  delay(50);
}