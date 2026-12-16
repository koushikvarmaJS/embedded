#include <Arduino.h>
#include <atomic>

#define INCREMENTS 1000000

volatile int unsafeCounter = 0;
std::atomic<int> safeCounter(0);

std::atomic<int> tasksRemaining(0);

void counterTask(void *pvParameters) {
    for (int i = 0; i < INCREMENTS; i++) {
        unsafeCounter++;
        safeCounter.fetch_add(1, std::memory_order_relaxed);
    }
    tasksRemaining.fetch_sub(1, std::memory_order_release);
    vTaskDelete(NULL);
}

void setup() {
    Serial.begin(115200);
    while (!Serial.available()) {
        delay(10);
    }

    Serial.println("=== Atomic Counter Demo ===");
    Serial.printf("Each core increments both counters %d times.\n", INCREMENTS);
    Serial.printf("Expected total for each counter: %d\n\n", INCREMENTS * 2);

    tasksRemaining.store(2);

    xTaskCreatePinnedToCore(counterTask, "counterCore0", 2048, NULL, 1, NULL, 0);
    xTaskCreatePinnedToCore(counterTask, "counterCore1", 2048, NULL, 1, NULL, 1);

    // Wait for both tasks to finish
    while (tasksRemaining.load(std::memory_order_acquire) > 0) {
        delay(10);
    }

    Serial.println("--- Results ---");
    Serial.printf("Unsafe counter: %d  (expected %d) %s\n",
                  unsafeCounter, INCREMENTS * 2,
                  unsafeCounter == INCREMENTS * 2 ? "[OK]" : "[RACE DETECTED]");
    Serial.printf("Safe counter:   %d  (expected %d) %s\n",
                  safeCounter.load(), INCREMENTS * 2,
                  safeCounter.load() == INCREMENTS * 2 ? "[OK]" : "[ERROR]");
}

void loop() {}
