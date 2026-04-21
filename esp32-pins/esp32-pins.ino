#define TEST_LED 0
#define TEST_WS2812 0
#define TEST_RADAR 0

#define TEST_MLX90641 0

#define TEST_SDCARD 1

#if TEST_LED
const int ledPins[] = { 2, 41, 40, 39, 38, 47, 14, 19, 20 };
const int pinCount = sizeof(ledPins) / sizeof(ledPins[0]);
void setupLeds() {
  for (int i = 0; i < pinCount; i++) {
    pinMode(ledPins[i], OUTPUT);
    digitalWrite(ledPins[i], LOW);
  }
}
void loopLeds() {
  for (int i = 0; i < pinCount; i++) {
    int currentPin = ledPins[i];

    digitalWrite(currentPin, HIGH);

    delay(300);

    Serial.print("pin: ");
    Serial.println(currentPin);

    digitalWrite(currentPin, LOW);
  }
}
#endif

#if TEST_WS2812
#include <Adafruit_NeoPixel.h>
#define PIN 48
#define NUMPIXELS 1

Adafruit_NeoPixel pixels(NUMPIXELS, PIN, NEO_GRB + NEO_KHZ800);
void setupWS2812() {
  pixels.begin();
}
void loopWS2812() {
  static long firstPixelHue = 0;
  pixels.clear();
  pixels.setPixelColor(0, pixels.gamma32(pixels.ColorHSV(firstPixelHue)));
  pixels.show();
  firstPixelHue += 256;
  if (firstPixelHue >= 65536) firstPixelHue = 0;
  delay(5);
}

#endif


#if TEST_RADAR

#define RADAR_RX 40
#define RADAR_TX 41
#define RADAR_IO 39

void setupRadar() {
  Serial1.begin(115200, SERIAL_8N1, RADAR_RX, RADAR_TX);
  pinMode(RADAR_IO, INPUT);
  Serial.println("System Ready. Listening for data...");
}
void loopRadar() {
  static int lastGpioState = -1;
  int currentGpioState = digitalRead(RADAR_IO);
  if (currentGpioState != lastGpioState) {
    Serial.print("[GPIO Change] -> ");
    Serial.println(currentGpioState == HIGH ? "PERSON DETECTED" : "NO TARGET");
    lastGpioState = currentGpioState;
  }

  if (Serial1.available()) {
    String rawData = Serial1.readStringUntil('\n');
    rawData.trim();

    if (rawData.length() > 0) {
      int firstComma = rawData.indexOf(',');
      int lastComma = rawData.lastIndexOf(',');

      if (firstComma != -1 && lastComma != -1) {
        String statusStr = rawData.substring(0, firstComma);
        String distanceStr = rawData.substring(firstComma + 1, lastComma);
        String energyStr = rawData.substring(lastComma + 1);

        Serial.print("[DATA] Status: ");
        Serial.print(statusStr == "1" ? "OCCUPIED" : "VACANT");
        Serial.print(" | Distance: ");
        Serial.print(distanceStr);
        Serial.print(" | Energy: ");
        Serial.println(energyStr);
      } else {
        Serial.print("[RAW STRING]: ");
        Serial.println(rawData);
      }
    }
  }

  delay(10);
}

#endif


#if TEST_MLX90641
#include <Wire.h>
#include "MLX90641.h"


// Define I2C pins for ESP32-S3
#define I2C_SDA 38
#define I2C_SCL 39


//#define HEATMAP							// Uncomment for simple ASCII heatmap output to Serial Monitor instead of temperatures
//#define DEBUG                             // Show calculated and example values for calibration constants
#define OFFSET 0.0                          // Post-hoc cheap temperature adjustment (shift)
#define I2C_SPEED 100000                    // Set I2C clock speed (safe speed is 100 kHz, up to 400 kHz possible)
#define REFRESH_RATE 0x03                   // 0x00 (0.5 Hz) to 0x07 (64 Hz). Default: 0x03 (4 Hz)
#define SAMPLE_DELAY 300                    // delay between reading samples (see refresh rate table)
#define POR_DELAY SAMPLE_DELAY * 2.0 * 1.2  // delay required after power on reset (see refresh rate table)
#define CAL_INT -45.4209807273067           // Intercept of T_meas vs. T_o calibration curve (post-hoc calibration). My value: -45.4209807273067
#define CAL_SLOPE 2.64896693658985          // Slope of T_meas vs. T_o calibration curve (post-hoc calibration). My value: 2.64896693658985

MLX90641 myIRcam;  // declare an instance of class MLX90641


void setupMlx41() {
  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.begin(21, 22);                          // SDA, SCL for the ESP32 (SDA: GPIO 21, SDL: GPIO22). Change these to your I2C pins if using a different bus.
  Wire.setClock(I2C_SPEED);                    // set I2C clock speed (slower=more stable)
  if (myIRcam.setRefreshRate(REFRESH_RATE)) {  // set the page refresh rate (sampling frequency)
    Serial.println("Refresh rate adjusted.");
  } else {
    Serial.println("Error on adjusting refresh rate.");
  }
  delay(POR_DELAY);  // Power on reset delay (POR), see table above
  Serial.println("MLX90641 ESP32 Calibrated Read");
  // Read full EEPROM (0x2400..0x272F)
  if (!myIRcam.readEEPROMBlock(0x2400, EEPROM_WORDS, myIRcam.eeData)) {
    Serial.println("EEPROM read failed!");
    while (1) delay(1000);
  }

  // Mark bad pixels separately here (row indexes 0...11, col indexes 0..15)
  //myIRcam.badPixels[pixelAddr(9,14)]=true;    // mark pixel bad at row 9, column 14
  //myIRcam.badPixels[pixelAddr(11,0)]=true;    // mark pixel bad at row 11, column 0

  // Check EEPROM data:

  Serial.println("setup() First 16 words of EEPROM:");
  for (int i = 0; i < 16; i++) {
    Serial.println("EEPROM value at address: 0x" + String(0x2400 + i, HEX) + ", value: 0x" + String(eeData[i], HEX));
  }
  Serial.println("setup() Suspicious EEPROM value check:");
  for (int i = 0; i < EEPROM_WORDS; i++) {
    if (myIRcam.eeData[i] == 0x0000 || myIRcam.eeData[i] == 0xFFFF) {
      Serial.println("EEPROM value suspicious at address: 0x" + String(0x2400 + i, HEX) + ", value: 0x" + String(eeData[i], HEX));
    }
  }

  myIRcam.Vdd = myIRcam.readVdd();  // This should be close to 3.3V. Can read once in setup.
  myIRcam.Ta = myIRcam.readTa();    // should happen inside the loop
  Serial.print("Ambient temperature on start: ");
  Serial.println(myIRcam.Ta, 1);      // This should be close to ambient temperature (21°C?)
  myIRcam.readPixelOffset();          // only needs to be read once
  myIRcam.readAlpha();                // read sensitivities (fills alpha_pixel[])
  myIRcam.readKta();                  // read Kta coefficients (fills Kta[])
  myIRcam.readKv();                   // read Kv coefficients (fills Kv[])
  myIRcam.KsTa = myIRcam.readKsTa();  // read KsTa coefficient
  Serial.println("Finished: read KsTA.");
  myIRcam.readCT();                               // read 8 corner temperatures
  myIRcam.readKsTo();                             // read 8 KsTo coefficients
  myIRcam.readAlphaCorrRange();                   // read sensitivity correction coefficients
  myIRcam.Emissivity = myIRcam.readEmissivity();  // read Emissivity coefficient
  //myIRcam.Emissivity = 0.95;                    // un-comment to over-write Emissivity with hard-coded value here (e.g. 0.95)
  myIRcam.alpha_CP = myIRcam.readAlpha_CP();      // read Sensitivity alpha_CP coefficient
  myIRcam.pix_OS_ref_CP = myIRcam.readOff_CP();   // read offset CP (also called pix_OS_ref_CP)
  myIRcam.Kv_CP = myIRcam.readKv_CP();            // read Kv CP
  myIRcam.KTa_CP = myIRcam.readKTa_CP();          // read KTa_CP
  myIRcam.TGC = myIRcam.readTGC();                // read TGC - do this last (leaves setup function for some odd reason)

  Serial.println("Printing pixel address memory map: ");
  for (int i = 0; i < 192; i++) {
    Serial.print(i);
    Serial.print(", 0x0");
    Serial.print(myIRcam.pix_addr_S0(i), HEX);
    Serial.print(", 0x0");
    Serial.println(myIRcam.pix_addr_S1(i), HEX);
    delay(100);
  }
}

void loopMlx41() {
  unsigned long pollStart = millis();
  while (millis() - pollStart < 500) {  // 500ms max wait (adjust to > 1000 * 1.2 * (1/refresh_rate in Hz))
    if (myIRcam.isNewDataAvailable()) break;
    delay(10);  // Yield to prevent watchdog/I2C lockup
  }
  if (myIRcam.isNewDataAvailable()) {
    myIRcam.clearNewDataBit();

    myIRcam.readTempC();  // read the temperature

    Serial.println("\n16x12 Thermal Frame (Celsius calibrated):");
    for (int r = 0; r < 12; r++) {    // rows
      for (int c = 0; c < 16; c++) {  // columns
        // Two options here: final temperatures, or ASCII heat map:
        float lim1 = 23.0;  // low limit for heat map
        float lim2 = 25.0;  // middle limit for heat map
        float lim3 = 27.0;  // high limit for heat map
#ifdef HEATMAP
        if (myIRcam.T_o[r * 16 + c] > lim3) Serial.print("H");  // hot
        if (myIRcam.T_o[r * 16 + c] > lim2 && myIRcam.T_o[r * 16 + c] <= lim3) Serial.print("*");
        if (myIRcam.T_o[r * 16 + c] > lim1 && myIRcam.T_o[r * 16 + c] <= lim2) Serial.print(".");
        if (myIRcam.T_o[r * 16 + c] <= lim1) Serial.print("C");  // cold
#else
        Serial.print(myIRcam.T_o[r * 16 + c], 1);  // putting the data in a 16x12 grid
#endif
        Serial.print(" ");  // print divider for data (needed for both display modes)
      }
      Serial.println();
    }
    Serial.print("Ambient Temp (Ta): ");
    Serial.println(myIRcam.Ta, 1);
    // Calculate average temperature across all pixels
    float avg = 0.0;
    for (int i = 0; i < NUM_PIXELS; i++) {
      avg += myIRcam.T_o[i];
    }
    avg /= (float)NUM_PIXELS;
    Serial.print("Average Value: ");
    Serial.println(avg);
  } else {
    Serial.println("Timeout: No new data");
    return;  // Skip this frame
  }
  delay(SAMPLE_DELAY); 
}

// helper function to convert pixel row, col to 1D index array
int pixelAddr(int row, int col){
  return (row*16)+col; // convert row, col to 1D array index in 1D array of pixels (e.g. badPixels[])
}
#endif


#if TEST_SDCARD
#include "SD_MMC.h"
#include "FS.h"

#define SD_MMC_CLK 39
#define SD_MMC_CMD 38
#define SD_MMC_D0  40

void setupSDCard()
{
  SD_MMC.setPins(SD_MMC_CLK, SD_MMC_CMD, SD_MMC_D0);
  if(!SD_MMC.begin("/sdcard", true)){
        Serial.println("Failed to start SD");
        return;
    }
 
    uint8_t cardType = SD_MMC.cardType();
    if(cardType == CARD_NONE){
        Serial.println("Please insert SD card");
        return;
    }

    randomSeed(analogRead(0)); 
    File file = SD_MMC.open("/test.txt", FILE_WRITE);
    if(file){
        int randomNumber = random(1, 1000); 
        file.println("Hello ESP32-S3!");
        file.println(randomNumber); 
        file.close();
        Serial.printf("OK, Random number = %d.", randomNumber);
        Serial.println(" ");
    } else {
        Serial.println("error");
    }
    file = SD_MMC.open("/test.txt");
    if(file){
        while(file.available()){
            Serial.write(file.read());
        }
        file.close();
    }
}
void loopSDCard()
{

}
#endif 

void setup() {
  Serial.begin(115200);
  while (!Serial) delay(10);
  Serial.setDebugOutput(true);
  Serial.println("setup!");

  digitalWrite(48, LOW);

#if TEST_LED
  setupLeds();
#endif

#if TEST_WS2812
  setupWS2812();
#endif

#if TEST_RADAR
  setupRadar();
#endif

#if TEST_MLX90641
  setupMlx41();
#endif

#if TEST_SDCARD
  setupSDCard();
#endif

}

void loop() {
  //Serial.println("++");

#if TEST_LED
  loopLeds();
#endif

#if TEST_WS2812
  loopWS2812();
#endif


#if TEST_RADAR
  loopRadar();
#endif

#if TEST_MLX90641
  loopMlx41();
#endif

#if TEST_SDCARD
  loopSDCard();
#endif
}
