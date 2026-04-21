#include <WiFi.h>
#include <Wire.h>
#include "src/MLX9064X_I2C_Driver.h"

// ============================================
// Switch sensor: USE_MLX90641 or USE_MLX90640
// ============================================
#define USE_MLX90641 //USE_MLX90640
const char* ssid = "*****";
const char* password = "*****";

#ifdef USE_MLX90641
  #include "src/MLX90641_API.h"
  #define MLX_COLS       16
  #define MLX_ROWS       12
  #define MLX_PIXELS     192
  #define MLX_EE_SIZE    832
  #define MLX_FRAME_SIZE 242
  typedef paramsMLX90641        mlx_params_t;
  #define MLX_DumpEE            MLX90641_DumpEE
  #define MLX_ExtractParameters MLX90641_ExtractParameters
  #define MLX_GetFrameData      MLX90641_GetFrameData
  #define MLX_GetTa             MLX90641_GetTa
  #define MLX_CalculateTo       MLX90641_CalculateTo
  #define MLX_SetRefreshRate    MLX90641_SetRefreshRate
#else
  #include "src/MLX90640_API.h"
  #define MLX_COLS       32
  #define MLX_ROWS       24
  #define MLX_PIXELS     768
  #define MLX_EE_SIZE    832
  #define MLX_FRAME_SIZE 834
  typedef paramsMLX90640        mlx_params_t;
  #define MLX_DumpEE            MLX90640_DumpEE
  #define MLX_ExtractParameters MLX90640_ExtractParameters
  #define MLX_GetFrameData      MLX90640_GetFrameData
  #define MLX_GetTa             MLX90640_GetTa
  #define MLX_CalculateTo       MLX90640_CalculateTo
  #define MLX_SetRefreshRate    MLX90640_SetRefreshRate
#endif

#define I2C_SDA 38
#define I2C_SCL 39



const uint8_t MLX_address = 0x33;
#define TA_SHIFT 8

float mlxTo[MLX_PIXELS];
int mlxCols = MLX_COLS;
int mlxRows = MLX_ROWS;
int mlxPixels = MLX_PIXELS;

static mlx_params_t mlxParams;
static bool mlx_ready = false;

void startHttpServer();

void setup() {
  Serial.begin(115200);
  Serial.printf("Start MLX sensor (%dx%d) ...\n", MLX_COLS, MLX_ROWS);

  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setClock(400000);

  Wire.beginTransmission(MLX_address);
  if (Wire.endTransmission() != 0) {
    Serial.println("MLX sensor not detected. Check wiring.");
    while (1) delay(1000);
  }
  Serial.println("MLX sensor online!");

  uint16_t eeData[MLX_EE_SIZE];
  int status = MLX_DumpEE(MLX_address, eeData);
  if (status != 0) {
    Serial.println("Failed to load system parameters");
  }

  status = MLX_ExtractParameters(eeData, &mlxParams);
  if (status != 0) {
    Serial.printf("Parameter extraction failed: %d\n", status);
  }

  MLX_SetRefreshRate(MLX_address, 0x05); // 16Hz

  mlx_ready = true;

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
  if (!mlx_ready) return;

  uint16_t frameData[MLX_FRAME_SIZE];
  int status = MLX_GetFrameData(MLX_address, frameData);
  if (status < 0) {
    Serial.printf("GetFrame Error: %d\n", status);
    delay(50);
    return;
  }

  float Ta = MLX_GetTa(frameData, &mlxParams);
  float tr = Ta - TA_SHIFT;
  float emissivity = 0.95;

  MLX_CalculateTo(frameData, &mlxParams, emissivity, tr, mlxTo);

  delay(30);
}
