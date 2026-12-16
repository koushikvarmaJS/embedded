/*
 * ESP32-S3 Dual-Core: Wi-Fi AP + HTTP Server (Core 0) & Accelerometer Reader (Core 1)
 */

#include <Arduino.h>

#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include "LIS3DHTR.h"

// ---------- Configuration ----------
const char* AP_SSID     = "ESP32-Accel";
const char* AP_PASSWORD = "12345678";  // min 8 chars for WPA2

// LIS3DHTR I2C address
#define LIS3DHTR_ADDR  0x19

LIS3DHTR<TwoWire> lis;

// ---------- Shared Data (protected by mutex) ----------
SemaphoreHandle_t dataMutex;
volatile float accelX = 0.0f;
volatile float accelY = 0.0f;
volatile float accelZ = 0.0f;
volatile bool  sensorOk = false;

// ---------- Web Server ----------
WebServer server(80);

// ---------- HTML Page ----------
const char HTML_PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>ESP32-S3 Accelerometer</title>
  <style>
    * { box-sizing: border-box; margin: 0; padding: 0; }
    body {
      font-family: 'Segoe UI', system-ui, sans-serif;
      background: #1a1a2e;
      color: #eee;
      display: flex;
      justify-content: center;
      align-items: center;
      min-height: 100vh;
    }
    .card {
      background: #16213e;
      border-radius: 16px;
      padding: 32px;
      width: 340px;
      box-shadow: 0 8px 32px rgba(0,0,0,0.4);
    }
    h1 { font-size: 1.3rem; text-align: center; margin-bottom: 24px; color: #a8d8ea; }
    .axis {
      display: flex;
      justify-content: space-between;
      align-items: center;
      padding: 12px 0;
      border-bottom: 1px solid #2a2a4a;
    }
    .axis:last-child { border-bottom: none; }
    .label { font-weight: 600; font-size: 1.1rem; }
    .label.x { color: #ff6b6b; }
    .label.y { color: #51cf66; }
    .label.z { color: #339af0; }
    .value { font-size: 1.4rem; font-variant-numeric: tabular-nums; }
    .status {
      text-align: center;
      margin-top: 16px;
      font-size: 0.8rem;
      color: #666;
    }
    .error { color: #ff6b6b; text-align: center; padding: 20px; }
  </style>
</head>
<body>
  <div class="card">
    <h1>3-Axis Accelerometer</h1>
    <div id="data">
      <div class="axis"><span class="label x">X</span><span class="value" id="vx">--</span></div>
      <div class="axis"><span class="label y">Y</span><span class="value" id="vy">--</span></div>
      <div class="axis"><span class="label z">Z</span><span class="value" id="vz">--</span></div>
    </div>
    <div id="err" class="error" style="display:none">Sensor not detected</div>
    <div class="status">Updating every 200 ms</div>
  </div>
  <script>
    async function poll() {
      try {
        const r = await fetch('/data');
        const d = await r.json();
        if (d.ok) {
          document.getElementById('err').style.display = 'none';
          document.getElementById('data').style.display = 'block';
          document.getElementById('vx').textContent = d.x.toFixed(3) + ' g';
          document.getElementById('vy').textContent = d.y.toFixed(3) + ' g';
          document.getElementById('vz').textContent = d.z.toFixed(3) + ' g';
        } else {
          document.getElementById('data').style.display = 'none';
          document.getElementById('err').style.display = 'block';
        }
      } catch(e) {}
    }
    setInterval(poll, 200);
    poll();
  </script>
</body>
</html>
)rawliteral";

// ---------- HTTP Handlers ----------
void handleRoot() {
  server.send(200, "text/html", HTML_PAGE);
}

void handleData() {
  float x, y, z;
  bool ok;

  xSemaphoreTake(dataMutex, portMAX_DELAY);
  x  = accelX;
  y  = accelY;
  z  = accelZ;
  ok = sensorOk;
  xSemaphoreGive(dataMutex);

  String json = "{\"ok\":";
  json += ok ? "true" : "false";
  json += ",\"x\":"; json += String(x, 4);
  json += ",\"y\":"; json += String(y, 4);
  json += ",\"z\":"; json += String(z, 4);
  json += "}";

  server.send(200, "application/json", json);
}

// ---------- Accelerometer Task (pinned to Core 1) ----------
void accelTask(void* param) {

  lis.begin(Wire, LIS3DHTR_ADDR);
  lis.setOutputDataRate(LIS3DHTR_DATARATE_50HZ);
  lis.setFullScaleRange(LIS3DHTR_RANGE_2G);
  delay(100);

  bool ok = lis.isConnection();
  xSemaphoreTake(dataMutex, portMAX_DELAY);
  sensorOk = ok;
  xSemaphoreGive(dataMutex);

  if (!ok) {
    Serial.println("[Core 1] LIS3DHTR not found! Check wiring.");
  } else {
    Serial.println("[Core 1] LIS3DHTR initialized.");
  }

  for (;;) {
    if (ok) {
      float x, y, z;
      lis.getAcceleration(&x, &y, &z);

      xSemaphoreTake(dataMutex, portMAX_DELAY);
      accelX = x;
      accelY = y;
      accelZ = z;
      xSemaphoreGive(dataMutex);
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

// ---------- Setup (runs on Core 0) ----------
void setup() {
  Serial.begin(115200);
  while (!Serial.available()) delay(10);
  delay(500);
  Serial.println("\n=== ESP32-S3 Dual-Core Accel Server ===");

  dataMutex = xSemaphoreCreateMutex();

  // Start accelerometer task on Core 1
  xTaskCreatePinnedToCore(
    accelTask,   // function
    "AccelTask", // name
    4096,        // stack size
    NULL,        // parameter
    1,           // priority
    NULL,        // handle
    1            // core
  );

  // Start Wi-Fi AP on Core 0
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  delay(200);
  Serial.print("[Core 0] AP started. Connect to: ");
  Serial.println(AP_SSID);
  Serial.print("[Core 0] Open http://");
  Serial.println(WiFi.softAPIP());

  // Register HTTP routes
  server.on("/",     handleRoot);
  server.on("/data", handleData);
  server.begin();
  Serial.println("[Core 0] HTTP server running.");
}

// ---------- Loop (Core 0 — handles HTTP) ----------
void loop() {
  server.handleClient();
  delay(2); // yield to Wi-Fi stack
}