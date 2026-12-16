/**
 * main.cpp — Edge Impulse Continuous Audio Inference
 * Target  : Seeed Studio XIAO ESP32-S3 Sense
 *           (PlatformIO / Arduino 3.x framework, ESP-IDF v5.x)
 * Model   : 1-second window, 16 kHz mono
 * Mic     : MSM261D3526H1CPM — onboard PDM mic on the Sense expansion board,
 *           hardwired to GPIO 42 (CLK) and GPIO 41 (DATA) via the B2B connector
 *
 * ┌──────────────────────────────────────────────────────────────────────┐
 * │  No external microphone wiring is needed. The mic is built into the  │
 * │  Sense expansion board and connected internally. Just attach the      │
 * │  expansion board to the XIAO via the B2B connector.                  │
 * └──────────────────────────────────────────────────────────────────────┘
 *
 * Trigger : None — inference runs continuously via a background FreeRTOS task
 *
 * ┌──────────────────────────────────────────────────────────────────────┐
 * │  SERIAL MONITOR NOTE                                                  │
 * │  The XIAO ESP32-S3 uses native USB (no UART bridge chip). You must    │
 * │  open the Serial Monitor AFTER the board has fully booted, or the     │
 * │  "while (!Serial)" gate in setup() will hold execution indefinitely.  │
 * │  In PlatformIO, set monitor_speed = 115200 and connect after reset.   │
 * └──────────────────────────────────────────────────────────────────────┘
 *
 * PlatformIO (platformio.ini):
 *   [env:xiao_esp32s3_sense]
 *   platform  = espressif32
 *   framework = arduino
 *   board     = seeed_xiao_esp32s3
 *   monitor_speed = 115200
 *
 * Edge Impulse SDK macros used:
 *   EI_CLASSIFIER_FREQUENCY          — PCM sample rate (e.g. 16000 Hz)
 *   EI_CLASSIFIER_RAW_SAMPLE_COUNT   — samples per inference window (e.g. 16000)
 *   EI_CLASSIFIER_LABEL_COUNT        — number of output classes
 */

/* ── Includes ──────────────────────────────────────────────────────────── */
#include <Arduino.h>
#include <ESP_I2S.h>
#include <Yes_No_inferencing.h>   // <- rename to match your export

/* ── Pin definitions ───────────────────────────────────────────────────── */
// Onboard mic pins — fixed by the Sense PCB, do not change
#define PDM_CLK_PIN     42   // GPIO 42 → MSM261D3526H1CPM CLK
#define PDM_DATA_PIN    41   // GPIO 41 → MSM261D3526H1CPM DATA

#define LED_PIN         21   // Built-in LED (active LOW)

/* ── Audio parameters ──────────────────────────────────────────────────── */
// Must match your Edge Impulse project settings.
#define SAMPLE_RATE     EI_CLASSIFIER_FREQUENCY          // typically 16000 Hz
#define SAMPLE_COUNT    EI_CLASSIFIER_RAW_SAMPLE_COUNT   // typically 16000 (1 s)

// MSM261D3526H1CPM datasheet: power-up time up to 20 ms.
// 30 ms gives comfortable margin above the spec.
#define WARMUP_MS       30

// DMA chunk size for each I2S read in the capture task
#define CAPTURE_CHUNK   2048

// Minimum confidence to report a detection (0.0–1.0)
#define CONFIDENCE_THRESHOLD  0.7f

/* ── Inference buffer ──────────────────────────────────────────────────── */
typedef struct {
    int16_t  *buffer;
    uint8_t   buf_ready;
    uint32_t  buf_count;
    uint32_t  n_samples;
} inference_t;

/* ── Globals ───────────────────────────────────────────────────────────── */
static I2SClass    i2s;
static inference_t inference;
static int16_t     capture_buf[CAPTURE_CHUNK];
static bool        record_status = false;
static bool        debug_nn      = false;

/* ── Forward declarations ──────────────────────────────────────────────── */
static bool i2s_init();
static bool inference_start(uint32_t n_samples);
static void inference_end();
static bool inference_record();
static void capture_task(void *arg);
static void audio_callback(uint32_t n_bytes);
static void run_inference();
static int  get_audio_signal_data(size_t offset, size_t length, float *out_ptr);

/* ── PDM initialisation ────────────────────────────────────────────────── */
static bool i2s_init()
{
    // Dedicated PDM RX pin setter — no BCLK, WS, or MCLK needed for PDM
    i2s.setPinsPdmRx(PDM_CLK_PIN, PDM_DATA_PIN);

    // I2S_MODE_PDM_RX  : PDM receive path with hardware decimation to PCM
    // 16-bit width     : only supported width for PDM RX
    // MONO             : single onboard mic; L/R is fixed to GND on the PCB
    bool ok = i2s.begin(I2S_MODE_PDM_RX,
                        SAMPLE_RATE,
                        I2S_DATA_BIT_WIDTH_16BIT,
                        I2S_SLOT_MODE_MONO);

    if (!ok) {
        Serial.println("[ERROR] i2s.begin(I2S_MODE_PDM_RX) failed.");
        return false;
    }

    // Discard the first WARMUP_MS of samples to clear the MSM261's power-up
    // transient before any inference recording starts.
    const size_t warmup_samples = (size_t)(SAMPLE_RATE * WARMUP_MS / 1000);
    char *discard = (char *)malloc(warmup_samples * sizeof(int16_t));
    if (discard) {
        i2s.readBytes(discard, warmup_samples * sizeof(int16_t));
        free(discard);
    }

    return true;
}

/* ── Fill inference buffer one DMA chunk at a time ─────────────────────── */
static void audio_callback(uint32_t n_bytes)
{
    for (uint32_t i = 0; i < n_bytes >> 1; i++) {
        inference.buffer[inference.buf_count++] = capture_buf[i];

        if (inference.buf_count >= inference.n_samples) {
            inference.buf_count = 0;
            inference.buf_ready = 1;
        }
    }
}

/* ── FreeRTOS task: continuously reads I2S and feeds the inference buffer ─ */
static void capture_task(void *arg)
{
    const int32_t bytes_to_read = (uint32_t)arg;

    while (record_status) {
        size_t got = i2s.readBytes((char *)capture_buf, bytes_to_read);

        if (got <= 0) {
            Serial.printf("[ERROR] i2s.readBytes() returned %d\n", got);
        } else {
            if (got < (size_t)bytes_to_read)
                Serial.println("[WARN] Partial I2S read");

            // Scale up to compensate for the mic's low output level
            for (int x = 0; x < bytes_to_read / 2; x++)
                capture_buf[x] = (int16_t)(capture_buf[x]) * 8;

            if (record_status)
                audio_callback(bytes_to_read);
        }
    }

    vTaskDelete(NULL);
}

/* ── Allocate inference buffer and launch the capture task ─────────────── */
static bool inference_start(uint32_t n_samples)
{
    inference.buffer = (int16_t *)malloc(n_samples * sizeof(int16_t));
    if (!inference.buffer) return false;

    inference.buf_count = 0;
    inference.n_samples = n_samples;
    inference.buf_ready = 0;

    ei_sleep(100);
    record_status = true;

    xTaskCreate(capture_task, "CaptureTask", 1024 * 32, (void *)CAPTURE_CHUNK, 10, NULL);

    return true;
}

/* ── Block until a full inference window is ready ──────────────────────── */
static bool inference_record()
{
    while (inference.buf_ready == 0) delay(10);
    inference.buf_ready = 0;
    return true;
}

/* ── Stop the capture task and free the inference buffer ───────────────── */
static void inference_end()
{
    record_status = false;
    ei_free(inference.buffer);
}

/* ── EI signal callback ────────────────────────────────────────────────── */
static int get_audio_signal_data(size_t offset, size_t length, float *out_ptr)
{
    numpy::int16_to_float(inference.buffer + offset, out_ptr, length);
    return EIDSP_OK;
}

/* ── Run Edge Impulse classifier and print results ─────────────────────── */
static void run_inference()
{
    signal_t signal;
    signal.total_length = SAMPLE_COUNT;
    signal.get_data     = &get_audio_signal_data;

    ei_impulse_result_t result = {};

    EI_IMPULSE_ERROR err = run_classifier(&signal, &result, debug_nn);
    if (err != EI_IMPULSE_OK) {
        Serial.printf("[ERROR] run_classifier() returned %d\n", err);
        return;
    }

    Serial.printf("[INF] DSP: %d ms  | Inference: %d ms  | Anomaly: %d ms\n",
                  result.timing.dsp,
                  result.timing.classification,
                  result.timing.anomaly);

    Serial.println("-- Scores --------------------------------------");
    for (uint16_t ix = 0; ix < EI_CLASSIFIER_LABEL_COUNT; ix++) {
        Serial.printf("  %-20s %.4f\n",
                      result.classification[ix].label,
                      result.classification[ix].value);
    }

#if EI_CLASSIFIER_HAS_ANOMALY == 1
    Serial.printf("  anomaly score       %.4f\n", result.anomaly);
#endif

    float   best_val = 0.0f;
    uint8_t best_idx = 0;
    for (uint16_t ix = 0; ix < EI_CLASSIFIER_LABEL_COUNT; ix++) {
        if (result.classification[ix].value > best_val) {
            best_val = result.classification[ix].value;
            best_idx = ix;
        }
    }

    bool is_yes = (best_val >= CONFIDENCE_THRESHOLD) &&
                  (strcmp(result.classification[best_idx].label, "yes") == 0);

    if (best_val >= CONFIDENCE_THRESHOLD) {
        Serial.printf(">>> DETECTED: %s (%.1f%%)\n",
                      result.classification[best_idx].label,
                      best_val * 100.0f);
    } else {
        Serial.printf(">>> No confident detection (best: %s @ %.1f%%)\n",
                      result.classification[best_idx].label,
                      best_val * 100.0f);
    }

    digitalWrite(LED_PIN, is_yes ? LOW : HIGH);

    Serial.println("------------------------------------------------\n");
}

/* ── Arduino setup ─────────────────────────────────────────────────────── */
void setup()
{
    Serial.begin(115200);

    while (!Serial.available()) delay(10);
    Serial.read();

    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, HIGH);  // off initially

    Serial.println("\n=== Edge Impulse Continuous Audio Inference (XIAO ESP32-S3 Sense) ===");
    Serial.printf("  Microphone    : MSM261D3526H1CPM (onboard PDM)\n");
    Serial.printf("  PDM CLK       : GPIO %d\n", PDM_CLK_PIN);
    Serial.printf("  PDM DATA      : GPIO %d\n", PDM_DATA_PIN);
    Serial.printf("  Sample rate   : %d Hz\n", SAMPLE_RATE);
    Serial.printf("  Window size   : %d samples (1 s)\n", SAMPLE_COUNT);
    Serial.printf("  Classes       : %d\n", EI_CLASSIFIER_LABEL_COUNT);
    Serial.printf("  Confidence threshold: %.2f\n", CONFIDENCE_THRESHOLD);

    if (!i2s_init()) {
        Serial.println("[FATAL] PDM init failed — halting.");
        while (true) delay(1000);
    }

    Serial.println("\nStarting continuous inference in 2 seconds...");
    ei_sleep(2000);

    if (!inference_start(EI_CLASSIFIER_RAW_SAMPLE_COUNT)) {
        Serial.printf("[FATAL] Could not allocate audio buffer (size %d) — halting.\n",
                      EI_CLASSIFIER_RAW_SAMPLE_COUNT);
        while (true) delay(1000);
    }

    Serial.println("Recording...\n");
}

/* ── Arduino loop ──────────────────────────────────────────────────────── */
void loop()
{
    if (!inference_record()) {
        Serial.println("[ERROR] Failed to record audio.");
        return;
    }

    run_inference();
}

#if !defined(EI_CLASSIFIER_SENSOR) || EI_CLASSIFIER_SENSOR != EI_CLASSIFIER_SENSOR_MICROPHONE
#error "Invalid model for current sensor."
#endif
