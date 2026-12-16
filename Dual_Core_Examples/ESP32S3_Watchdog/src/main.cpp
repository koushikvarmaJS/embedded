#include <Arduino.h>
#include <atomic>

/*
 * ESP32 Multicore Watchdog Timer Demo
 * 
 * This sketch demonstrates what happens when a task
 * on Core 0 hogs the CPU without yielding. The idle
 * task on that core gets starved, and the Task Watchdog
 * Timer (TWDT) fires after ~5 seconds.
 *
 * Core 0: Runs a busy-loop task (triggers watchdog)
 * Core 1: Runs loop() normally with a polite delay
 */

// Task handle for our badly-behaved task
TaskHandle_t hogTask;

std::atomic<long> counter{0};

void cpuHogTask(void *);

void setup() {
  Serial.begin(115200);

  delay(1000);

  Serial.println("=== ESP32 Watchdog Demo ===");
  Serial.printf("setup() running on Core %d\n", xPortGetCoreID());

  // Create a task pinned to Core 0 that will hog the CPU
  xTaskCreatePinnedToCore(
    cpuHogTask,       // Task function
    "CPU_Hog",        // Name
    2048,             // Stack size (bytes)
    NULL,             // Parameters
    1,                // Priority (above idle task at 0)
    &hogTask,         // Task handle
    0                 // Pin to Core 0
  );

  Serial.println("CPU hog task launched on Core 0.");
  Serial.println("Watchdog should trigger in ~5 seconds...\n");
}

void loop() {
  // loop() runs on Core 1 by default — behaving nicely
  Serial.printf("[Core %d] loop() is alive and well.\n", xPortGetCoreID());
  delay(1000);
}

// This task monopolizes Core 0 and never yields
void cpuHogTask(void *pvParameters) {
  Serial.printf("[Core %d] Hog task started. Entering tight loop...\n", xPortGetCoreID());

  // Spin forever without calling delay() or vTaskDelay()
  // This starves the idle task on Core 0, which is
  // responsible for feeding the watchdog timer.
  while (true) {
    counter.fetch_add(1, std::memory_order_relaxed);

    // Uncomment the line below to "fix" the watchdog issue:
    //vTaskDelay(1);  // Yield for 1 tick — lets idle task run
  }
}