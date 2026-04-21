#include <WiFi.h>

const char* ssid     = "*****";
const char* password = "*****";

#define RADAR_RX  40
#define RADAR_TX  41
#define RADAR_IO  39

#define MAX_LINES    200
#define MAX_LINE_LEN 128

struct LineEntry {
  char text[MAX_LINE_LEN];
};

LineEntry lineBuffer[MAX_LINES];
volatile int lineHead = 0;
volatile int gpioState = 0;

void addLine(const char* text) {
  if (lineHead >= MAX_LINES) lineHead = 0;
  strncpy(lineBuffer[lineHead].text, text, MAX_LINE_LEN - 1);
  lineBuffer[lineHead].text[MAX_LINE_LEN - 1] = '\0';
  lineHead++;
}

void radarSendAT(const char* cmd) {
  Serial1.print(cmd);
  Serial1.print("\r\n");
  addLine(cmd);
}

void startHttpServer();

void setup() {
  Serial.begin(115200);
  Serial1.begin(115200, SERIAL_8N1, RADAR_RX, RADAR_TX);
  pinMode(RADAR_IO, INPUT);

  WiFi.begin(ssid, password);
  WiFi.setSleep(false);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected");
  startHttpServer();
  Serial.print("http://");
  Serial.println(WiFi.localIP());
}

void loop() {
  gpioState = digitalRead(RADAR_IO);

  if (Serial1.available()) {
    String line = Serial1.readStringUntil('\n');
    line.trim();
    if (line.length() > 0) {
      addLine(line.c_str());
    }
  }

  delay(5);
}
