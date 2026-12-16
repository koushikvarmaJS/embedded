#include <Arduino.h>
#include <esp_now.h>
#include <WiFi.h>
#define BUTTON_PIN D1

uint8_t peerMAC[] = {0xE8, 0xF6, 0x0A, 0x8B, 0x35, 0x5C};
// 20:6E:F1:88:0B:A8
typedef struct
{
  bool ledOn;
} Message;
Message outgoing;
bool ledState = false;
bool lastButtonState = LOW;
unsigned long lastDebounce = 0;
const unsigned long DEBOUNCE_MS = 200;
// Called after each send attempt
void onSent(const uint8_t *mac, esp_now_send_status_t status)
{
  Serial.print("Send status: ");
  Serial.println(status == ESP_NOW_SEND_SUCCESS ? "OK" : "FAIL");
}
// Called when a message arrives
void onReceive(const uint8_t *mac, const uint8_t *data, int len)
{
  if (len == sizeof(Message))
  {
    Message *msg = (Message *)data;
    // Active-low LED: LOW = on, HIGH = off
    digitalWrite(LED_BUILTIN, msg->ledOn ? LOW : HIGH);
    Serial.print("LED set to: ");
    Serial.println(msg->ledOn ? "ON" : "OFF");
  }
}
void setup()
{
  Serial.begin(115200);
  while (!Serial.available())
    delay(10);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, HIGH); // LED off at start
  WiFi.mode(WIFI_STA);
  WiFi.STA.begin();
  Serial.print("MAC: ");
  Serial.println(WiFi.macAddress());
  if (esp_now_init() != ESP_OK)
  {
    Serial.println("ESP-NOW init failed!");
    return;
  }
  esp_now_register_send_cb(esp_now_send_cb_t(onSent));
  esp_now_register_recv_cb(esp_now_recv_cb_t(onReceive));
  // Register partner as peer
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, peerMAC, 6);
  peer.channel = 0;
  peer.encrypt = false;
  if (esp_now_add_peer(&peer) != ESP_OK)
  {
    Serial.println("Failed to add peer!");
  }
  Serial.println("Ready. Press button to toggle partner LED.");
}
void loop()
{
  bool reading = digitalRead(BUTTON_PIN);
  if (reading != lastButtonState && (millis() - lastDebounce) > DEBOUNCE_MS)
  {
    lastDebounce = millis();
    lastButtonState = reading;
    if (reading == LOW)
    { // Button pressed (active-low)
      ledState = !ledState;
      outgoing.ledOn = ledState;
      esp_now_send(peerMAC, (uint8_t *)&outgoing,
                   sizeof(outgoing));
      Serial.print("Button pressed -> sending LED ");
      Serial.println(ledState ? "ON" : "OFF");
    }
  }
}

// E8:F6:0A:8B:35:5C Moses