#include <Arduino.h>
#include <Servo.h>

const int sensorPin = A0;
const int servoPin  = 5; 

Servo myservo;

void setup() {
  Serial.begin(115200);
  while (!Serial);
  myservo.attach(servoPin);

  Serial.println("rotate");
}

void loop() {
  int adcValue = analogRead(sensorPin);   
  int sensorAngle = map(adcValue, 0, 1023, 0, 300);
  int servoAngle  = map(sensorAngle, 0, 300, 0, 180);

  myservo.write(servoAngle);

  // Serial.print(adcValue);
  // Serial.print(sensorAngle);
  // Serial.println(servoAngle);

  delay(20); 
}