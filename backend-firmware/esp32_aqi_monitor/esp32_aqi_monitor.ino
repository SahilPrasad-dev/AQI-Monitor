#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include "bsec.h"
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "webpage.h"
 
// -------- WiFi --------
const char* ssid = "*****************";
const char* password = "*****************";
 
// -------- Webserver --------
WebServer server(80);
 
// -------- OLED --------
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define OLED_ADDR 0x3C
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
 
// -------- PMS7003 --------
#define PMS_RX 16
#define PMS_TX 17
HardwareSerial pmsSerial(2);
 
// -------- BME680 I2C --------
#define I2C_SDA 21
#define I2C_SCL 22
 
#ifndef LED_BUILTIN
#define LED_BUILTIN 2
#endif
 
Bsec iaqSensor;
 
struct PMS7003Data {
  uint16_t pm1_0_atm;
  uint16_t pm2_5_atm;
  uint16_t pm10_atm;
};
 
PMS7003Data pmsData;
 
uint16_t pm1_0 = 0;
uint16_t pm2_5 = 0;
uint16_t pm10 = 0;
 
float temperatureC = 0;
float humidityRH = 0;
float iaqValue = 0;
float co2Equivalent = 0;
float vocEquivalent = 0;
uint8_t iaqAccuracy = 0;
 
unsigned long lastSerialPrintTime = 0;
unsigned long lastDisplayUpdateTime = 0;
 
const unsigned long serialPrintInterval = 3000;
const unsigned long displayUpdateInterval = 500;
const unsigned long pageSwitchInterval = 5000;
 
bool readPMS7003(PMS7003Data &data);
void checkIaqSensorStatus();
void errLeds();
String getAccuracyText(uint8_t accuracy);
String getAirQualityStatus(float iaq);
String getJsonReadings();
void updateOLED();
void showPage1();
void showPage2();
 
void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}
 
void handleReadings() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", getJsonReadings());
}
 
void handleNotFound() {
  server.send(404, "text/plain", "404 Not Found");
}
 
void setup() {
  Serial.begin(115200);
  delay(1000);
 
  Serial.println("\nESP32 PMS7003 + BME680 + OLED + Webserver");
 
  Wire.begin(I2C_SDA, I2C_SCL);
 
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println("OLED not found.");
  } else {
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.println("Air Quality");
    display.println("Starting...");
    display.display();
  }
 
  pmsSerial.begin(9600, SERIAL_8N1, PMS_RX, PMS_TX);
 
  // BME680 address 0x77
  iaqSensor.begin(BME68X_I2C_ADDR_HIGH, Wire);
  checkIaqSensorStatus();
 
  bsec_virtual_sensor_t sensorList[5] = {
    BSEC_OUTPUT_IAQ,
    BSEC_OUTPUT_CO2_EQUIVALENT,
    BSEC_OUTPUT_BREATH_VOC_EQUIVALENT,
    BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_TEMPERATURE,
    BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_HUMIDITY
  };
 
  iaqSensor.updateSubscription(sensorList, 5, BSEC_SAMPLE_RATE_LP);
  checkIaqSensorStatus();
 
  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("Connecting WiFi");
  display.display();
 
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
 
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
 
  Serial.println();
  Serial.print("Dashboard IP: ");
  Serial.println(WiFi.localIP());
 
  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("WiFi Connected");
  display.println(WiFi.localIP());
  display.display();
  delay(1500);
 
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/readings", HTTP_GET, handleReadings);
  server.onNotFound(handleNotFound);
  server.begin();
 
  Serial.println("Webserver started.");
}
 
void loop() {
  server.handleClient();
 
  if (readPMS7003(pmsData)) {
    pm1_0 = pmsData.pm1_0_atm;
    pm2_5 = pmsData.pm2_5_atm;
    pm10 = pmsData.pm10_atm;
  }
 
  if (iaqSensor.run()) {
    temperatureC = iaqSensor.temperature;
    humidityRH = iaqSensor.humidity;
    iaqValue = iaqSensor.iaq;
    co2Equivalent = iaqSensor.co2Equivalent;
    vocEquivalent = iaqSensor.breathVocEquivalent;
    iaqAccuracy = iaqSensor.iaqAccuracy;
  } else {
    checkIaqSensorStatus();
  }
 
  if (millis() - lastDisplayUpdateTime >= displayUpdateInterval) {
    lastDisplayUpdateTime = millis();
    updateOLED();
  }
 
  if (millis() - lastSerialPrintTime >= serialPrintInterval) {
    lastSerialPrintTime = millis();
 
    Serial.println("================================");
    Serial.print("PM1.0: "); Serial.print(pm1_0); Serial.println(" ug/m3");
    Serial.print("PM2.5: "); Serial.print(pm2_5); Serial.println(" ug/m3");
    Serial.print("PM10 : "); Serial.print(pm10); Serial.println(" ug/m3");
    Serial.print("Temp : "); Serial.print(temperatureC, 2); Serial.println(" C");
    Serial.print("Hum  : "); Serial.print(humidityRH, 2); Serial.println(" %");
    Serial.print("IAQ  : "); Serial.print(iaqValue, 2);
    Serial.print(" | Accuracy: "); Serial.print(iaqAccuracy);
    Serial.print(" - "); Serial.println(getAccuracyText(iaqAccuracy));
    Serial.print("CO2  : "); Serial.print(co2Equivalent, 2); Serial.println(" ppm");
    Serial.print("VOC  : "); Serial.print(vocEquivalent, 2); Serial.println(" ppm");
    Serial.print("Web  : http://"); Serial.println(WiFi.localIP());
    Serial.println("================================\n");
  }
}
 
String getJsonReadings() {
  String json = "{";
  json += "\"pm1\":" + String(pm1_0) + ",";
  json += "\"pm25\":" + String(pm2_5) + ",";
  json += "\"pm10\":" + String(pm10) + ",";
  json += "\"temperature\":" + String(temperatureC, 2) + ",";
  json += "\"humidity\":" + String(humidityRH, 2) + ",";
  json += "\"iaq\":" + String(iaqValue, 2) + ",";
  json += "\"iaqAccuracy\":" + String(iaqAccuracy) + ",";
  json += "\"iaqAccuracyText\":\"" + getAccuracyText(iaqAccuracy) + "\",";
  json += "\"co2\":" + String(co2Equivalent, 2) + ",";
  json += "\"voc\":" + String(vocEquivalent, 2) + ",";
  json += "\"status\":\"" + getAirQualityStatus(iaqValue) + "\",";
  json += "\"calibrating\":" + String(iaqAccuracy == 0 ? "true" : "false") + ",";
  json += "\"ip\":\"" + WiFi.localIP().toString() + "\",";
  json += "\"uptime\":" + String(millis() / 1000);
  json += "}";
  return json;
}
 
void updateOLED() {
  if (((millis() / pageSwitchInterval) % 2) == 0) showPage1();
  else showPage2();
}
 
void showPage1() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
 
  display.setCursor(0, 0);
  display.print("PM1.0 : ");
  display.setTextSize(2);
  display.print(pm1_0);
  display.setTextSize(1);
  display.println(" ug");
 
  display.setCursor(0, 22);
  display.print("PM2.5 : ");
  display.setTextSize(2);
  display.print(pm2_5);
  display.setTextSize(1);
  display.println(" ug");
 
  display.setCursor(0, 44);
  display.print("PM10  : ");
  display.setTextSize(2);
  display.print(pm10);
  display.setTextSize(1);
  display.print(" ug");
 
  display.display();
}
 
void showPage2() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
 
  if (iaqAccuracy == 0) {
    display.setCursor(82, 0);
    display.print("CAL...");
  }
 
  display.setCursor(0, 0);
  display.print("Temp: ");
  display.print(temperatureC, 1);
  display.print(" C");
 
  display.setCursor(0, 13);
  display.print("Hum : ");
  display.print(humidityRH, 1);
  display.print(" %");
 
  display.setCursor(0, 26);
  display.print("IAQ : ");
  display.print(iaqValue, 1);
 
  display.setCursor(0, 39);
  display.print("CO2 : ");
  display.print(co2Equivalent, 0);
  display.print(" ppm");
 
  display.setCursor(0, 52);
  display.print("VOC : ");
  display.print(vocEquivalent, 2);
  display.print(" ppm");
 
  display.display();
}
 
bool readPMS7003(PMS7003Data &data) {
  if (pmsSerial.available() < 32) return false;
 
  while (pmsSerial.available() >= 32) {
    if (pmsSerial.read() == 0x42) {
      if (pmsSerial.peek() == 0x4D) break;
    }
  }
 
  if (pmsSerial.available() < 31) return false;
 
  uint8_t buffer[32];
  buffer[0] = 0x42;
  buffer[1] = pmsSerial.read();
 
  for (int i = 2; i < 32; i++) {
    buffer[i] = pmsSerial.read();
  }
 
  if (buffer[0] != 0x42 || buffer[1] != 0x4D) return false;
 
  uint16_t frameLength = (buffer[2] << 8) | buffer[3];
  if (frameLength != 28) return false;
 
  uint16_t sum = 0;
  for (int i = 0; i < 30; i++) {
    sum += buffer[i];
  }
 
  uint16_t checksum = (buffer[30] << 8) | buffer[31];
  if (sum != checksum) return false;
 
  data.pm1_0_atm = (buffer[10] << 8) | buffer[11];
  data.pm2_5_atm = (buffer[12] << 8) | buffer[13];
  data.pm10_atm  = (buffer[14] << 8) | buffer[15];
 
  return true;
}
 
String getAccuracyText(uint8_t accuracy) {
  if (accuracy == 0) return "Calibrating";
  if (accuracy == 1) return "Low";
  if (accuracy == 2) return "Medium";
  if (accuracy == 3) return "High";
  return "Unknown";
}
 
String getAirQualityStatus(float iaq) {
  if (iaq <= 50) return "Good";
  if (iaq <= 100) return "Moderate";
  if (iaq <= 150) return "Poor";
  if (iaq <= 200) return "Unhealthy";
  if (iaq <= 300) return "Very Unhealthy";
  return "Hazardous";
}
 
void checkIaqSensorStatus() {
  if (iaqSensor.bsecStatus != BSEC_OK) {
    if (iaqSensor.bsecStatus < BSEC_OK) {
      Serial.print("BSEC error code: ");
      Serial.println(iaqSensor.bsecStatus);
      while (1) errLeds();
    } else {
      Serial.print("BSEC warning code: ");
      Serial.println(iaqSensor.bsecStatus);
    }
  }
 
  if (iaqSensor.bme68xStatus != BME68X_OK) {
    if (iaqSensor.bme68xStatus < BME68X_OK) {
      Serial.print("BME68X error code: ");
      Serial.println(iaqSensor.bme68xStatus);
      while (1) errLeds();
    } else {
      Serial.print("BME68X warning code: ");
      Serial.println(iaqSensor.bme68xStatus);
    }
  }
}
 
void errLeds() {
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, HIGH);
  delay(100);
  digitalWrite(LED_BUILTIN, LOW);
  delay(100);
}