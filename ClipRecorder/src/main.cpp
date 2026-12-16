/**
 * main.cpp — Serial-triggered WAV recorder
 * Target   : Seeed Studio XIAO ESP32-S3 Sense
 *            (PlatformIO / Arduino 3.x framework, ESP-IDF v5.x)
 * Mic      : MSM261D3526H1CPM — onboard PDM mic, GPIO 42 (CLK) / GPIO 41 (DATA)
 * Storage  : onboard microSD slot, GPIO 21 (CS) / 7 (SCK) / 8 (MISO) / 9 (MOSI)
 *
 * ── Serial commands ──────────────────────────────────────────────────────
 *   rec          Record a 10-second clip and save as <prefix>_N.wav
 *   <any word>   Set that word as the filename prefix; resets counter to 1
 *   (empty)      Ignored
 *
 * Example session:
 *   > rec           saves file_1.wav
 *   > rec           saves file_2.wav
 *   > dog           prefix is now "dog", counter reset to 1
 *   > rec           saves dog_1.wav
 *   > rec           saves dog_2.wav
 *
 * ── WAV format ───────────────────────────────────────────────────────────
 *   PCM, 16-bit signed, mono, 16 000 Hz
 *   Standard 44-byte RIFF/WAVE/fmt /data header
 *   Duration: 10 s  ->  320 000 bytes of audio data per file
 *
 * ── Memory strategy ──────────────────────────────────────────────────────
 *   The full 320 KB clip is captured into a single heap buffer.
 *   ps_malloc() is tried first to use the 8 MB PSRAM on this board;
 *   it falls back to internal SRAM only if PSRAM is unavailable.
 *
 * ── GPIO 21 note ─────────────────────────────────────────────────────────
 *   GPIO 21 doubles as LED_BUILTIN on the XIAO main board AND as SD CS on
 *   the Sense expansion board.  While the expansion board is attached the
 *   LED cannot be used independently — do not call digitalWrite(21, ...).
 *
 * ── platformio.ini ───────────────────────────────────────────────────────
 *   [env:xiao_esp32s3_sense]
 *   platform                        = espressif32
 *   framework                       = arduino
 *   board                           = seeed_xiao_esp32s3
 *   build_flags                     =
 *       -DARDUINO_USB_CDC_ON_BOOT=1
 *       -DBOARD_HAS_PSRAM
 *   board_build.arduino.memory_type = qio_opi
 *   monitor_speed                   = 115200
 */

/* ── Includes ──────────────────────────────────────────────────────────── */
#include <Arduino.h>
#include <ESP_I2S.h>
#include <math.h>
#include <SD.h>
#include <SPI.h>

/* ── Onboard mic pins (hardwired on Sense expansion PCB) ───────────────── */
#define PDM_CLK_PIN     42
#define PDM_DATA_PIN    41

/* ── Onboard SD card pins (hardwired on Sense expansion PCB) ───────────── */
#define SD_CS_PIN       21
#define SD_SCK_PIN      7
#define SD_MISO_PIN     8
#define SD_MOSI_PIN     9

/* ── Audio / recording parameters ─────────────────────────────────────── */
#define SAMPLE_RATE       16000
#define RECORD_SECS       10
#define NUM_CHANNELS      1
#define BITS_PER_SAMPLE   16

static const uint32_t TOTAL_SAMPLES = (uint32_t)SAMPLE_RATE * RECORD_SECS * NUM_CHANNELS;
static const uint32_t AUDIO_BYTES   = TOTAL_SAMPLES * (BITS_PER_SAMPLE / 8);   // 320 000

/* ── PDM warm-up ───────────────────────────────────────────────────────── */
#define WARMUP_MS   30   // MSM261 power-up spec 20 ms; 30 ms for margin

/* ── WAV header (44 bytes, little-endian PCM) ──────────────────────────── */
struct __attribute__((packed)) WavHeader {
    char     riff_id[4];        // "RIFF"
    uint32_t riff_size;         // file size - 8
    char     wave_id[4];        // "WAVE"
    char     fmt_id[4];         // "fmt "
    uint32_t fmt_size;          // 16 for PCM
    uint16_t audio_format;      // 1 = PCM
    uint16_t num_channels;
    uint32_t sample_rate;
    uint32_t byte_rate;         // sample_rate * channels * bits/8
    uint16_t block_align;       // channels * bits/8
    uint16_t bits_per_sample;
    char     data_id[4];        // "data"
    uint32_t data_size;         // audio payload bytes
};

/* ── State ─────────────────────────────────────────────────────────────── */
static I2SClass  i2s;
static String    g_prefix  = "file";
static uint32_t  g_counter = 1;

/* ── Forward declarations ──────────────────────────────────────────────── */
static bool   init_mic();
static bool   init_sd();
static bool   record_and_save();
static void   normalize_samples(int16_t *samples, uint32_t n_samples);
static bool   write_wav(const char *path, const int16_t *samples, uint32_t n);
static void   fill_wav_header(WavHeader &h, uint32_t n_samples);
static String next_filename();
static void   process_command(const String &cmd);

/* ────────────────────────────────────────────────────────────────────────
 *  WAV header
 * ──────────────────────────────────────────────────────────────────────── */
static void fill_wav_header(WavHeader &h, uint32_t n_samples)
{
    const uint32_t data_bytes  = n_samples * (BITS_PER_SAMPLE / 8);
    const uint16_t block_align = (uint16_t)(NUM_CHANNELS * (BITS_PER_SAMPLE / 8));
    const uint32_t byte_rate   = (uint32_t)SAMPLE_RATE * block_align;

    memcpy(h.riff_id,  "RIFF", 4);
    h.riff_size       = 36 + data_bytes;
    memcpy(h.wave_id,  "WAVE", 4);
    memcpy(h.fmt_id,   "fmt ", 4);
    h.fmt_size        = 16;
    h.audio_format    = 1;
    h.num_channels    = (uint16_t)NUM_CHANNELS;
    h.sample_rate     = (uint32_t)SAMPLE_RATE;
    h.byte_rate       = byte_rate;
    h.block_align     = block_align;
    h.bits_per_sample = (uint16_t)BITS_PER_SAMPLE;
    memcpy(h.data_id,  "data", 4);
    h.data_size       = data_bytes;
}

/* ────────────────────────────────────────────────────────────────────────
 *  Filename helper
 * ──────────────────────────────────────────────────────────────────────── */
static String next_filename()
{
    return String("/") + g_prefix + "_" + String(g_counter) + ".wav";
}

/* ────────────────────────────────────────────────────────────────────────
 *  Microphone init
 * ──────────────────────────────────────────────────────────────────────── */
static bool init_mic()
{
    i2s.setPinsPdmRx(PDM_CLK_PIN, PDM_DATA_PIN);

    if (!i2s.begin(I2S_MODE_PDM_RX,
                   SAMPLE_RATE,
                   I2S_DATA_BIT_WIDTH_16BIT,
                   I2S_SLOT_MODE_MONO)) {
        Serial.println("[ERROR] i2s.begin(I2S_MODE_PDM_RX) failed.");
        return false;
    }

    // Discard power-up transient (MSM261 spec: up to 20 ms)
    const size_t warmup_bytes = (size_t)(SAMPLE_RATE * WARMUP_MS / 1000)
                                * sizeof(int16_t);
    char *discard = (char *)malloc(warmup_bytes);
    if (discard) {
        i2s.readBytes(discard, warmup_bytes);
        free(discard);
    }
    return true;
}

/* ────────────────────────────────────────────────────────────────────────
 *  SD card init
 * ──────────────────────────────────────────────────────────────────────── */
static bool init_sd()
{
    // The Sense expansion board routes the SD slot to non-default SPI pins,
    // so the bus must be configured explicitly before SD.begin().
    SPI.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);

    if (!SD.begin(SD_CS_PIN)) {
        Serial.println("[ERROR] SD.begin() failed.");
        Serial.println("        Ensure a FAT32-formatted card is fully inserted.");
        return false;
    }

    uint64_t mb = SD.cardSize() / (1024ULL * 1024ULL);
    Serial.printf("[SD]  Card: %llu MB  |  Free: %llu MB\n",
                  mb, (SD.totalBytes() - SD.usedBytes()) / (1024ULL * 1024ULL));
    return true;
}

/* ────────────────────────────────────────────────────────────────────────
 *  Write WAV file
 * ──────────────────────────────────────────────────────────────────────── */
static bool write_wav(const char *path, const int16_t *samples, uint32_t n_samples)
{
    // Remove any existing file with the same name so FILE_WRITE starts fresh
    if (SD.exists(path)) SD.remove(path);

    File f = SD.open(path, FILE_WRITE);
    if (!f) {
        Serial.printf("[ERROR] Cannot open %s for writing.\n", path);
        return false;
    }

    WavHeader hdr;
    fill_wav_header(hdr, n_samples);

    if (f.write((const uint8_t *)&hdr, sizeof(hdr)) != sizeof(hdr)) {
        Serial.println("[ERROR] Partial write of WAV header.");
        f.close();
        return false;
    }

    const size_t audio_bytes = n_samples * sizeof(int16_t);
    size_t written = f.write((const uint8_t *)samples, audio_bytes);
    f.close();

    if (written != audio_bytes) {
        Serial.printf("[ERROR] Audio write incomplete: %u / %u bytes.\n",
                      written, (unsigned)audio_bytes);
        return false;
    }
    return true;
}

/* ────────────────────────────────────────────────────────────────────────
 *  Recenter audio around 0 and scale peak to 80% of int16 full scale
 * ──────────────────────────────────────────────────────────────────────── */
static void normalize_samples(int16_t *samples, uint32_t n_samples)
{
    if (!samples || n_samples == 0) return;

    int64_t sum = 0;
    for (uint32_t i = 0; i < n_samples; ++i) sum += samples[i];

    const float mean = (float)sum / (float)n_samples;

    float peak = 0.0f;
    for (uint32_t i = 0; i < n_samples; ++i) {
        float centered = (float)samples[i] - mean;
        float magnitude = fabsf(centered);
        if (magnitude > peak) peak = magnitude;
    }

    if (peak < 1.0f) {
        for (uint32_t i = 0; i < n_samples; ++i) samples[i] = 0;
        return;
    }

    const float target_peak = 32767.0f * 0.8f;
    const float scale = target_peak / peak;

    for (uint32_t i = 0; i < n_samples; ++i) {
        float normalized = ((float)samples[i] - mean) * scale;
        if (normalized > 32767.0f) normalized = 32767.0f;
        if (normalized < -32768.0f) normalized = -32768.0f;
        samples[i] = (int16_t)lroundf(normalized);
    }
}

/* ────────────────────────────────────────────────────────────────────────
 *  Record 10 s, then save to SD
 * ──────────────────────────────────────────────────────────────────────── */
static bool record_and_save()
{
    String filename = next_filename();
    Serial.printf("[REC] Recording %d s  ->  %s\n", RECORD_SECS, filename.c_str());

    // Prefer PSRAM (8 MB available on this board) to keep internal SRAM free
    int16_t *buf = (int16_t *)ps_malloc(AUDIO_BYTES);
    if (!buf) buf = (int16_t *)malloc(AUDIO_BYTES);
    if (!buf) {
        Serial.printf("[ERROR] Cannot allocate %lu bytes for audio buffer.\n",
                      (unsigned long)AUDIO_BYTES);
        return false;
    }

    // --- Capture ---
    uint32_t total = 0;
    while (total < TOTAL_SAMPLES) {
        size_t got = i2s.readBytes(
            (char *)(buf + total),
            (TOTAL_SAMPLES - total) * sizeof(int16_t)
        );
        if (got == 0) {
            Serial.println("[ERROR] i2s.readBytes() returned 0 — aborting.");
            free(buf);
            return false;
        }
        total += (uint32_t)(got / sizeof(int16_t));
    }
    Serial.printf("[REC] Captured %lu samples.\n", (unsigned long)total);

    // Remove DC offset and normalize each clip before writing it to disk.
    normalize_samples(buf, total);
    Serial.println("[REC] Centered samples on 0 and scaled peak to 80%.");

    // --- Save ---
    Serial.printf("[SD]  Writing %s ...\n", filename.c_str());
    bool ok = write_wav(filename.c_str(), buf, total);
    free(buf);

    if (ok) {
        uint32_t file_bytes = (uint32_t)sizeof(WavHeader) + total * sizeof(int16_t);
        Serial.printf("[OK]  Saved %s  (%lu bytes, %.1f s)\n",
                      filename.c_str(),
                      (unsigned long)file_bytes,
                      (float)total / SAMPLE_RATE);
        g_counter++;
    }
    return ok;
}

/* ────────────────────────────────────────────────────────────────────────
 *  Process one line from Serial Monitor
 * ──────────────────────────────────────────────────────────────────────── */
static void process_command(const String &raw)
{
    String cmd = raw;
    cmd.trim();
    if (cmd.length() == 0) return;

    if (cmd.equalsIgnoreCase("rec")) {
        record_and_save();
        return;
    }

    // Any other word becomes the new prefix.
    // Sanitize: allow alphanumeric, underscore, hyphen only.
    String sanitised = "";
    for (size_t i = 0; i < cmd.length(); i++) {
        char c = cmd.charAt(i);
        if (isAlphaNumeric(c) || c == '_' || c == '-') sanitised += c;
    }

    if (sanitised.length() == 0) {
        Serial.println("[WARN] No valid characters in prefix — unchanged.");
        return;
    }
    if (sanitised.length() > 32) sanitised = sanitised.substring(0, 32); // FAT limit guard

    g_prefix  = sanitised;
    g_counter = 1;
    Serial.printf("[CFG] Prefix -> \"%s\"  |  Next file: %s\n",
                  g_prefix.c_str(), next_filename().c_str());
}

/* ────────────────────────────────────────────────────────────────────────
 *  Arduino setup
 * ──────────────────────────────────────────────────────────────────────── */
void setup()
{
    Serial.begin(115200);

    while (!Serial.available()) delay(10);
    Serial.read(); // Clear the initial byte that triggered the loop exit

    Serial.println("\n=== XIAO ESP32-S3 Sense  —  WAV Recorder ===");
    Serial.printf("  Mic     : PDM  CLK=GPIO%d  DATA=GPIO%d\n",
                  PDM_CLK_PIN, PDM_DATA_PIN);
    Serial.printf("  SD SPI  : CS=GPIO%d  SCK=GPIO%d  MISO=GPIO%d  MOSI=GPIO%d\n",
                  SD_CS_PIN, SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN);
    Serial.printf("  Audio   : %d Hz  %d-bit  mono  %d s/clip  (%lu KB/clip)\n",
                  SAMPLE_RATE, BITS_PER_SAMPLE, RECORD_SECS,
                  (unsigned long)(AUDIO_BYTES / 1024));

    Serial.print("Initialising mic ... ");
    if (!init_mic()) { Serial.println("[FATAL] halting."); while (true) delay(1000); }
    Serial.println("OK");

    Serial.print("Initialising SD  ... ");
    if (!init_sd())  { Serial.println("[FATAL] halting."); while (true) delay(1000); }
    Serial.println("OK");

    Serial.println();
    Serial.println("Commands (type and press Enter):");
    Serial.println("  rec       — record a 10-second clip");
    Serial.println("  <word>    — set filename prefix (resets counter to 1)");
    Serial.printf("\nCurrent prefix: \"%s\"  |  Next file: %s\n",
                  g_prefix.c_str(), next_filename().c_str());
    Serial.print("> ");
}

/* ────────────────────────────────────────────────────────────────────────
 *  Arduino loop
 * ──────────────────────────────────────────────────────────────────────── */
void loop()
{
    if (Serial.available() > 0) {
        String line = Serial.readStringUntil('\n');
        process_command(line);

        // Reprint prompt after every command completes
        Serial.printf("\nPrefix: \"%s\"  |  Next: %s\n> ",
                      g_prefix.c_str(), next_filename().c_str());
    }
}