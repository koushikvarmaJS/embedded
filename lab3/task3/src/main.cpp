#include <Arduino.h>
#include <U8g2lib.h>
#include <Wire.h>

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);

void setup(void) {
  u8g2.begin();
}

void loop(void) {
  u8g2.clearBuffer();

  u8g2.drawEllipse(64, 32, 63, 31);

  u8g2.setFont(u8g2_font_ncenB08_tr);
  u8g2.setCursor(28, 36);
  u8g2.print("Hello World!");

  u8g2.sendBuffer();
}

//128x64 Display