#include <esp_now.h>
#include <WiFi.h>
#include "SD_MMC.h"
#include "FS.h"

// ===================
// SD Card pins
// ===================
#define SD_MMC_CLK 39
#define SD_MMC_CMD 38
#define SD_MMC_D0  40

// ===================
// LED
// ===================
#define LED_PIN 2

// ===================
// ESP-NOW protocol (must match client)
// ===================
#define ESPNOW_MAX_DATA    250
#define PACKET_HEADER_SIZE 10
#define CHUNK_DATA_SIZE    (ESPNOW_MAX_DATA - PACKET_HEADER_SIZE)

typedef struct __attribute__((packed)) {
    uint16_t image_id;
    uint16_t chunk_index;
    uint16_t total_chunks;
    uint32_t total_size;
} PacketHeader;

// ===================
// Image buffer - receive all chunks in memory, then write once
// ===================
#define MAX_IMAGE_SIZE (128 * 1024)  // 128KB

static uint8_t *imageBuffer = NULL;
static uint16_t currentImageId = 0xFFFF;
static uint16_t currentTotalChunks = 0;
static uint32_t currentImageSize = 0;
static uint16_t chunksReceived = 0;
static volatile bool imageReady = false;
static uint32_t imageCounter = 0;
static bool sdReady = false;

void ledFastBlink(int times, int interval_ms = 50) {
    for (int i = 0; i < times; i++) {
        digitalWrite(LED_PIN, HIGH);
        delay(interval_ms);
        digitalWrite(LED_PIN, LOW);
        delay(interval_ms);
    }
}
void ledBlink() {
    digitalWrite(LED_PIN, HIGH);
    delay(30);
    digitalWrite(LED_PIN, LOW);
}

void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
    if (len < PACKET_HEADER_SIZE || !imageBuffer) return;

    const PacketHeader *hdr = (const PacketHeader *)data;
    uint16_t dataLen = len - PACKET_HEADER_SIZE;

    // New image
    if (hdr->image_id != currentImageId) {
        currentImageId = hdr->image_id;
        currentTotalChunks = hdr->total_chunks;
        currentImageSize = hdr->total_size;
        chunksReceived = 0;

        if (currentImageSize > MAX_IMAGE_SIZE) {
            Serial.printf("Image too large: %u bytes, skipping\n", currentImageSize);
            currentImageId = 0xFFFF;
            return;
        }
    }

    // Skip if image was rejected
    if (hdr->image_id != currentImageId) return;

    // Copy chunk data to correct position in buffer
    uint32_t offset = (uint32_t)hdr->chunk_index * CHUNK_DATA_SIZE;
    if (offset + dataLen <= MAX_IMAGE_SIZE) {
        memcpy(imageBuffer + offset, data + PACKET_HEADER_SIZE, dataLen);
        chunksReceived++;
    }

    // All chunks received
    if (chunksReceived == currentTotalChunks) {
        imageReady = true;
    }
}

bool saveImage() {
    char filename[64];
    char dirname[64];
    unsigned long ts = millis() / 1000;
    unsigned long h4 = ts / (60 * 60 * 4);
    snprintf(dirname, sizeof(dirname), "/images_%04lu", h4);
    if (!SD_MMC.exists(dirname)) {
        SD_MMC.mkdir(dirname);
    }

    snprintf(filename, sizeof(filename), "%s/img_%05lu_%04lu.jpg", dirname, imageCounter, ts);

    File file = SD_MMC.open(filename, FILE_WRITE);
    if (!file) {
        Serial.printf("Failed to open %s\n", filename);
        return false;
    }

    size_t written = file.write(imageBuffer, currentImageSize);
    file.close();

    if (written != currentImageSize) {
        Serial.printf("SD write error: %u/%u\n", written, currentImageSize);
        return false;
    }

    Serial.printf("Saved: %s (%u bytes)\n", filename, currentImageSize);
    imageCounter++;
    return true;
}

bool initSDCard() {
    SD_MMC.setPins(SD_MMC_CLK, SD_MMC_CMD, SD_MMC_D0);
    if (!SD_MMC.begin("/sdcard", true)) {
        Serial.println("SD card mount failed");
        return false;
    }

    uint8_t cardType = SD_MMC.cardType();
    if (cardType == CARD_NONE) {
        Serial.println("No SD card inserted");
        return false;
    }
    Serial.printf("SD card ready, size: %lluMB\n", SD_MMC.totalBytes() / (1024 * 1024));
    return true;
}

void initESPNow() {
    if (esp_now_init() != ESP_OK) {
        Serial.println("ESP-NOW init failed");
        while (1) { delay(1000); }
    }

    esp_now_register_recv_cb(onDataRecv);
    Serial.println("ESP-NOW init OK, waiting for images...");
}

void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println("\n=== ESP-NOW Image Server ===");

    pinMode(LED_PIN, OUTPUT);

    // Init WiFi STA mode first to get MAC
    WiFi.mode(WIFI_STA);
    delay(100);
    Serial.print("Server MAC Address: ");
    Serial.println(WiFi.macAddress());

    // Allocate image buffer from PSRAM if available, otherwise DRAM
    if (psramFound()) {
        imageBuffer = (uint8_t *)ps_malloc(MAX_IMAGE_SIZE);
        Serial.println("Image buffer in PSRAM");
    } else {
        imageBuffer = (uint8_t *)malloc(MAX_IMAGE_SIZE);
        Serial.println("Image buffer in DRAM");
    }
    if (!imageBuffer) {
        Serial.println("Failed to allocate image buffer!");
        while (1) { delay(1000); }
    }

    // Init SD card
    sdReady = initSDCard();
    if (!sdReady) {
        Serial.println("WARNING: SD card not available");
    }

    // Init ESP-NOW
    initESPNow();

    Serial.println("Server ready!");
}

void loop() {
    if (imageReady) {
        ledBlink();
        Serial.printf("Image #%d complete, %u bytes, %d chunks\n",
            currentImageId, currentImageSize, currentTotalChunks);

        if (sdReady) {
            if (saveImage()) {
                Serial.println("Image saved OK");
            } else {
                Serial.println("Image save failed");
            }
        }

        imageReady = false;
        currentImageId = 0xFFFF;
        ledBlink();
    }
    delay(1);
}
