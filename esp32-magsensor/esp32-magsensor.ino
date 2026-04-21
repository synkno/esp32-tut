#include <WiFi.h>
#include <Wire.h>
#include <Preferences.h>
#include <Adafruit_Sensor.h>
#include "src/DFRobot_BMM350.h"
#include "src/Adafruit_HMC5883_U.h"
#include "src/Adafruit_MMC56x3.h"

const char* ssid = "*****";
const char* password = "*****";

#define I2C_SDA 38
#define I2C_SCL 39

// Sensor instances
DFRobot_BMM350_I2C bmm350(&Wire, I2C_ADDRESS);
Adafruit_HMC5883_Unified hmc5883(12345);
Adafruit_MMC5603 mmc5603(12345);

Preferences prefs;

// 0=BMM350, 1=HMC5883L, 2=MMC5603
volatile int currentSensor = 0;
volatile bool sensorRunning = false;
volatile bool sensorInited = false;

// Sensor data for web display
volatile float magX = 0, magY = 0, magZ = 0, magHeading = 0;
volatile bool magDataReady = false;

// Log buffer for web
#define MAX_LINES    200
#define MAX_LINE_LEN 128

struct LineEntry {
  char text[MAX_LINE_LEN];
};

LineEntry lineBuffer[MAX_LINES];
volatile int lineHead = 0;

void addLogLine(const char* fmt, ...) {
  if (lineHead >= MAX_LINES) return;
  va_list args;
  va_start(args, fmt);
  vsnprintf(lineBuffer[lineHead].text, MAX_LINE_LEN, fmt, args);
  va_end(args);
  lineHead++;
}

void startHttpServer();

void saveSensorChoice(int sensor) {
  prefs.begin("magsensor", false);
  prefs.putInt("sensor", sensor);
  prefs.end();
}

int loadSensorChoice() {
  prefs.begin("magsensor", true);
  int s = prefs.getInt("sensor", 0);
  prefs.end();
  return s;
}

bool initSensor(int sensor) {
  Wire.begin(I2C_SDA, I2C_SCL);
  sensorInited = false;

  if (sensor == 0) {
    // BMM350
    int r = bmm350.begin();
    if (r != 0) {
      addLogLine("BMM350 init failed, code: %d", r);
      return false;
    }
    bmm350.setOperationMode(eBmm350NormalMode);
    bmm350.setPresetMode(BMM350_PRESETMODE_HIGHACCURACY, BMM350_DATA_RATE_25HZ);
    bmm350.setMeasurementXYZ();
    addLogLine("BMM350 init success!");
  } else if (sensor == 1) {
    // HMC5883L
    if (!hmc5883.begin()) {
      addLogLine("HMC5883L not detected! Check wiring.");
      return false;
    }
    addLogLine("HMC5883L init success!");
  } else if (sensor == 2) {
    // MMC5603
    if (!mmc5603.begin(MMC56X3_DEFAULT_ADDRESS, &Wire)) {
      addLogLine("MMC5603 not detected! Check wiring.");
      return false;
    }
    addLogLine("MMC5603 init success!");
  }

  sensorInited = true;
  return true;
}

void setup() {
  Serial.begin(115200);
  Serial.println("MagSensor Test");

  Wire.begin(I2C_SDA, I2C_SCL);

  currentSensor = loadSensorChoice();
  Serial.printf("Loaded sensor choice: %d\n", currentSensor);

  WiFi.begin(ssid, password);
  WiFi.setSleep(false);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected");

  startHttpServer();

  Serial.print("Ready! http://");
  Serial.println(WiFi.localIP());
}

void loop() {
  if (!sensorRunning || !sensorInited) {
    delay(30);
    return;
  }

  if (currentSensor == 0) {
    // BMM350
    sBmm350MagData_t magData = bmm350.getGeomagneticData();
    magX = magData.float_x;
    magY = magData.float_y;
    magZ = magData.float_z;
    magHeading = bmm350.getCompassDegree();
  } else if (currentSensor == 1) {
    // HMC5883L
    sensors_event_t event;
    hmc5883.getEvent(&event);
    magX = event.magnetic.x;
    magY = event.magnetic.y;
    magZ = event.magnetic.z;
    float heading = atan2(event.magnetic.y, event.magnetic.x);
    heading += 0.22;
    if (heading < 0) heading += 2 * PI;
    if (heading > 2 * PI) heading -= 2 * PI;
    magHeading = heading * 180 / M_PI;
  } else if (currentSensor == 2) {
    // MMC5603
    sensors_event_t event;
    mmc5603.getEvent(&event);
    magX = event.magnetic.x;
    magY = event.magnetic.y;
    magZ = event.magnetic.z;
    float heading = (atan2(event.magnetic.y, event.magnetic.x) * 180) / M_PI;
    if (heading < 0) heading = 360 + heading;
    magHeading = heading;
  }
  magDataReady = true;

  delay(30);
}
