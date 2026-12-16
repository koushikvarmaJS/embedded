//
// Code based:
// https://mjrovai.github.io/XIAO_Big_Power_Small_Board-ebook/chapter_3-1.html
//

#include <Arduino.h>
#include <IRremote.h>

const byte IR_RECEIVE_PIN=A0;

void setup() {
    Serial.begin(115200);
    while (!Serial.available()) {
        delay(10); // wait for serial port to connect. Needed for native USB
    }
    Serial.read(); // clear the initial input buffer

    Serial.println(F("Enabling IRin"));
    IrReceiver.begin(IR_RECEIVE_PIN,ENABLE_LED_FEEDBACK); // Start infrared decoding
    Serial.print(F("Ready to receive IR signals at pin "));
    Serial.println(IR_RECEIVE_PIN);
    delay(1000);
}

void loop() {
    if (IrReceiver.decode()) // Decode successfully, receive a set of infrared signals
   {
      Serial.println(IrReceiver.decodedIRData.command, HEX); // Output infrared decoding result (hexadecimal)
      Serial.println(IrReceiver.decodedIRData.command); // Output infrared decoding result (octal)
      delay(100);
      IrReceiver.resume(); // Receive the next set of values
   }
}