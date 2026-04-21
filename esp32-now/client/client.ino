#include <esp_now.h>
#include <WiFi.h>
#include "src/esp_ov2640.h"

// ===================
// Camera model
// ===================
//#define CAMERA_MODEL_WROVER_KIT
//#define CAMERA_MODEL_ESP_EYE
#define CAMERA_MODEL_ESP32S3_EYE
//#define CAMERA_MODEL_AI_THINKER
//#define CAMERA_MODEL_XIAO_ESP32S3
#include "camera_pins.h"

/* 
FRAMESIZE_QVGA: 320x240 
FRAMESIZE_HVGA: 480 x 320 
FRAMESIZE_VGA: 640 x 480
FRAMESIZE_SVGA: 800 x 600
FRAMESIZE_XGA: 1024 x 768
*/
#define CAM_FRAME_SIZE    FRAMESIZE_SVGA   
#define CAM_JPEG_QUALITY  20               // 0-63, Lower value = higher quality. 12-20 is the recommended sweet spot
#define SEND_INTERVAL_MS  1000             // send image every 1 second

// Server MAC address - change to your server's MAC
uint8_t serverMAC[] = {0xCC, 0xBA, 0x97, 0x04, 0x26, 0x54};

// ===================
// ESP-NOW protocol
// ===================
#define ESPNOW_MAX_DATA    250
#define PACKET_HEADER_SIZE 10
#define CHUNK_DATA_SIZE    (ESPNOW_MAX_DATA - PACKET_HEADER_SIZE)  // 240 bytes

typedef struct __attribute__((packed)) {
    uint16_t image_id;
    uint16_t chunk_index;
    uint16_t total_chunks;
    uint32_t total_size;
} PacketHeader;

// ===================
// LED
// ===================
#define LED_PIN 2

// ===================
// Globals
// ===================
static uint16_t imageId = 0;
static volatile bool sendDone = true;
static esp_now_peer_info_t peerInfo;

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

void onDataSent(const wifi_tx_info_t *tx_info, esp_now_send_status_t status) {
    sendDone = true;
}

bool initCamera() {
    camera_config_t config;
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer = LEDC_TIMER_0;
    config.pin_d0 = Y2_GPIO_NUM;
    config.pin_d1 = Y3_GPIO_NUM;
    config.pin_d2 = Y4_GPIO_NUM;
    config.pin_d3 = Y5_GPIO_NUM;
    config.pin_d4 = Y6_GPIO_NUM;
    config.pin_d5 = Y7_GPIO_NUM;
    config.pin_d6 = Y8_GPIO_NUM;
    config.pin_d7 = Y9_GPIO_NUM;
    config.pin_xclk = XCLK_GPIO_NUM;
    config.pin_pclk = PCLK_GPIO_NUM;
    config.pin_vsync = VSYNC_GPIO_NUM;
    config.pin_href = HREF_GPIO_NUM;
    config.pin_sccb_sda = SIOD_GPIO_NUM;
    config.pin_sccb_scl = SIOC_GPIO_NUM;
    config.pin_pwdn = PWDN_GPIO_NUM;
    config.pin_reset = RESET_GPIO_NUM;
    config.xclk_freq_hz = 20000000;
    config.frame_size = CAM_FRAME_SIZE;
    config.pixel_format = PIXFORMAT_JPEG;
    config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
    config.fb_location = CAMERA_FB_IN_PSRAM;
    config.jpeg_quality = CAM_JPEG_QUALITY;
    config.fb_count = 1;

    if (psramFound()) {
        Serial.println("PSRAM found");
        config.fb_count = 2;
        config.grab_mode = CAMERA_GRAB_LATEST;
    } else {
        Serial.println("PSRAM not found, forcing QVGA");
        config.frame_size = FRAMESIZE_QVGA;
        config.fb_location = CAMERA_FB_IN_DRAM;
    }

    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
        Serial.printf("Camera init failed: 0x%x\n", err);
        return false;
    }

    sensor_t *s = esp_camera_sensor_get();
    if (s->id.PID == OV2640_PID) {
        s->set_vflip(s, 1);
        s->set_brightness(s, 1);
        s->set_saturation(s, -2);
    }
#if defined(CAMERA_MODEL_ESP32S3_EYE)
    s->set_vflip(s, 1);
#endif

    Serial.println("Camera init OK");
    return true;
}

bool initESPNow() {
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();

    if (esp_now_init() != ESP_OK) {
        Serial.println("ESP-NOW init failed");
        return false;
    }

    esp_now_register_send_cb(onDataSent);

    memcpy(peerInfo.peer_addr, serverMAC, 6);
    peerInfo.channel = 0;
    peerInfo.encrypt = false;

    if (esp_now_add_peer(&peerInfo) != ESP_OK) {
        Serial.println("Failed to add peer");
        return false;
    }

    Serial.println("ESP-NOW init OK");
    Serial.printf("Server MAC: %02X:%02X:%02X:%02X:%02X:%02X\n",
        serverMAC[0], serverMAC[1], serverMAC[2],
        serverMAC[3], serverMAC[4], serverMAC[5]);
    return true;
}

bool sendImage(camera_fb_t *fb) {
    uint16_t totalChunks = (fb->len + CHUNK_DATA_SIZE - 1) / CHUNK_DATA_SIZE;
    uint8_t packet[ESPNOW_MAX_DATA];

    Serial.printf("Sending image #%d, size=%u, chunks=%d\n", imageId, fb->len, totalChunks);

    for (uint16_t i = 0; i < totalChunks; i++) {
        PacketHeader *hdr = (PacketHeader *)packet;
        hdr->image_id = imageId;
        hdr->chunk_index = i;
        hdr->total_chunks = totalChunks;
        hdr->total_size = fb->len;

        uint32_t offset = i * CHUNK_DATA_SIZE;
        uint16_t dataLen = CHUNK_DATA_SIZE;
        if (offset + dataLen > fb->len) {
            dataLen = fb->len - offset;
        }
        memcpy(packet + PACKET_HEADER_SIZE, fb->buf + offset, dataLen);

        sendDone = false;
        esp_err_t result = esp_now_send(serverMAC, packet, PACKET_HEADER_SIZE + dataLen);
        if (result != ESP_OK) {
            Serial.printf("Send chunk %d failed: %d\n", i, result);
            return false;
        }

        // Wait for send callback
        unsigned long waitStart = millis();
        while (!sendDone && (millis() - waitStart < 100)) {
            delay(1);
        }
        if (!sendDone) {
            Serial.printf("Send chunk %d timeout\n", i);
            return false;
        }

        delay(1);
    }

    imageId++;
    return true;
}

void setup() {
    Serial.begin(115200);
    Serial.println("\n=== ESP-NOW Camera Client ===");

    pinMode(LED_PIN, OUTPUT);

    // Fast blink during startup
    ledFastBlink(10);

    if (!initCamera()) {
        Serial.println("Camera init failed, halting");
        while (1) { ledFastBlink(3, 200); delay(1000); }
    }
    ledFastBlink(5);

    if (!initESPNow()) {
        Serial.println("ESP-NOW init failed, halting");
        while (1) { ledFastBlink(3, 200); delay(1000); }
    }
    ledFastBlink(5);

    Serial.println("Ready! Sending images...");
}

void loop() {
    unsigned long startTime = millis();

    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
        Serial.println("Camera capture failed");
        delay(1000);
        return;
    }

    if (sendImage(fb)) {
        Serial.printf("Image #%d sent OK (%u bytes)\n", imageId - 1, fb->len);
        ledBlink();
    } else {
        Serial.println("Image send failed");
    }

    esp_camera_fb_return(fb);

    // Wait remaining time to maintain interval
    unsigned long elapsed = millis() - startTime;
    if (elapsed < SEND_INTERVAL_MS) {
        delay(SEND_INTERVAL_MS - elapsed);
    }
}
