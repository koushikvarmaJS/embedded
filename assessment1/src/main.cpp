// Koushik
// After all the declarations in setup and global, loop checks
// if the light is on or off, and if its off no logs are required,
// If its on the logs keep adding to the SD card and the yellow light
// on SAMD21 with percentage and time on OLED Display.

// /Users/percocets/.platformio/penv/bin/pio run -e seeed_xiao_esp32s3
// /Users/percocets/.platformio/penv/bin/pio run -e seeed_xiao_samd21

// Cannot make it work for ESP32S3, but works for SAMD21.
// No logs or any error for ESP323S3, the serial monitor is just blank.
// Maybe the pins are wrong, but I have tried all the pins for SDA and SCL, but still no luck.

#include <Arduino.h>
#include <U8g2lib.h>
#include <Wire.h>
#include <PCF8563.h>
#include <SPI.h>
#include <SdFat.h>

#ifdef ARDUINO_ARCH_ESP32
  #define ADC_MAX 4095
#else
  #define ADC_MAX 1023
#endif

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);

const int lightPin = A0;
const int buttonPin = D1;
const int ledPin = LED_BUILTIN;
bool lightOn = false;
unsigned long eventStart = 0;
unsigned long lastUpdate = 0;
unsigned long totalLightOnTime = 0;
Time startTime;
Time endTime;
PCF8563 pcf;
SdFat SD;
File32 logFile;

void setup() {
  Serial.begin(115200);
  while (!Serial);
  pinMode(lightPin, INPUT);
  pinMode(buttonPin, INPUT_PULLUP);
  pinMode(ledPin, OUTPUT);
  u8g2.begin();
  // Wire.begin();
  #ifdef ARDUINO_ARCH_ESP32
    Wire.begin();
  #else
    Wire.begin(); 
  #endif
  pcf.init();
  // Setting
  pcf.stopClock(); //stop the clock
  pcf.setYear(26); //set year
  pcf.setMonth(3); //set month
  pcf.setDay(10); //set date
  pcf.setHour(10); //set hour
  pcf.setMinut(33); //set minute
  pcf.setSecond(0); //set second

  pcf.startClock();

  if (!SD.begin(SD_CS_PIN)) {
    Serial.println("SD initialization failed!");
    while (1);
  }
  Serial.println("SD card ready");

  if (SD.exists("light_log.txt")) {
    SD.remove("light_log.txt");
  }

  logFile = SD.open("light_log.txt", FILE_WRITE);
  logFile.close();
}

void loop() {
  u8g2.clearBuffer();
  int rawValue = analogRead(lightPin);
  float percent = (rawValue /  (float) ADC_MAX) * 100.0;
  Time nowTime = pcf.getTime();

  char timeStr[20];
  sprintf(timeStr,"%02d:%02d:%02d", nowTime.hour, nowTime.minute,nowTime.second);
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.drawStr(0,12,timeStr);

  char percentStr[10];
  dtostrf(percent, 4, 1, percentStr);
  char lightStr[20];
  sprintf(lightStr,"Light: %s%%", percentStr);

  u8g2.drawStr(0,40,lightStr);

  if(lightOn){
    u8g2.drawDisc(120, 6, 4); 
  }else{
    u8g2.drawCircle(120, 6, 4);
  }

  if(lightOn){
    unsigned long eventSeconds = (millis() - eventStart) / 1000;
    char eventStr[20];
    sprintf(eventStr,"Event: %lu s", eventSeconds);
    u8g2.drawStr(0,55,eventStr);
  }

  if (percent > 50.0 && !lightOn) {
    lightOn = true;
    eventStart = millis();
    lastUpdate = eventStart;
    startTime = pcf.getTime();
    Serial.println("Light is ON");
    digitalWrite(ledPin, LOW);
  }

  if (lightOn && percent > 50.0) {
    unsigned long now = millis();
    totalLightOnTime += now - lastUpdate;
    lastUpdate = now;
  }

  if (percent <= 50.0 && lightOn) {
    lightOn = false;
    unsigned long eventDuration = millis() - eventStart;
    endTime = pcf.getTime();
    Serial.print("Light OFF, light on duration: ");
    Serial.print(eventDuration / 1000.0);
    Serial.println(" seconds");
    // Logfile
    logFile = SD.open("light_log.txt", FILE_WRITE);
    if (logFile) {

      char startStr[25];
      char endStr[25];

      sprintf(startStr,"%02d:%02d:%02d:%02d:%02d:%02d",
        startTime.year,startTime.month,startTime.day,
        startTime.hour,startTime.minute,startTime.second);

      sprintf(endStr,"%02d:%02d:%02d:%02d:%02d:%02d",
        endTime.year,endTime.month,endTime.day,
        endTime.hour,endTime.minute,endTime.second);

      logFile.print(startStr);
      logFile.print(",");
      logFile.print(endStr);
      logFile.print(",");
      logFile.println(eventDuration/1000);

      logFile.close();

      Serial.println("Event logged to SD");
    }

    // reopening to read
    logFile = SD.open("light_log.txt");
  if (logFile) {
    Serial.println("light_log.txt:");

    while (logFile.available()) {
      Serial.write(logFile.read());
    }

    logFile.close();
  } else {
    Serial.println("error opening test.txt");
  }
    eventStart = 0;
    lastUpdate = 0;
    digitalWrite(ledPin, HIGH);
  }

  if (digitalRead(buttonPin) == LOW) { 
    Serial.print("Total light ON time: ");
    Serial.print(totalLightOnTime / 1000.0);
    Serial.println(" seconds");
    digitalWrite(ledPin, HIGH);
    u8g2.clearBuffer();
    char totalStr[25];
    sprintf(totalStr,"Total: %lu s", totalLightOnTime/1000);
    u8g2.setFont(u8g2_font_ncenB08_tr);
    u8g2.drawStr(10,40,totalStr);

    u8g2.sendBuffer();
    while (1) { delay(100); }
  }
  u8g2.sendBuffer();

  delay(100);
}