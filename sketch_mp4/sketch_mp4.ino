#include <WiFi.h>
#include <DHT.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "mbedtls/aes.h"
#include "mbedtls/base64.h"

// ---------------------- CONFIGURATION ----------------------
#define INDICATOR_LED 2  // LED indicator pin
#define SENSOR_PIN 33    // DHT11 data pin
#define SENSOR_TYPE DHT11
#define POST_INTERVAL 10000  // 10 seconds

const char* WIFI_SSID = "Teja";
const char* WIFI_PASS = "12345678";
const char* SERVER_URL = "http://192.168.1.207:5001/upload";  // Flask endpoint

// ---------------------- AES CONFIG ----------------------
const uint8_t aesKey[16] = {
  0x00, 0x01, 0x02, 0x03,
  0x04, 0x05, 0x06, 0x07,
  0x08, 0x09, 0x0A, 0x0B,
  0x0C, 0x0D, 0x0E, 0x0F
};
#define IV_SIZE 16

// ---------------------- SENSOR ----------------------
DHT sensor(SENSOR_PIN, SENSOR_TYPE);

// Calibration offsets
float tempOffset = 0.0, humidityOffset = 0.0;
float lastAvgTemp = 25.0, lastAvgHumidity = 50.0;
const int CALIBRATION_READINGS = 10;

// ---------------------- HELPER FUNCTIONS ----------------------
String base64Encode(const uint8_t* data, size_t len) {
  size_t outLen = 0;
  mbedtls_base64_encode(nullptr, 0, &outLen, data, len);
  uint8_t* out = new uint8_t[outLen + 1];
  mbedtls_base64_encode(out, outLen, &outLen, data, len);
  out[outLen] = '\0';
  String result = String((char*)out);
  delete[] out;
  return result;
}

uint8_t* pkcs7_pad(const uint8_t* in, size_t inLen, size_t blockSize, size_t& outLen) {
  size_t pad = blockSize - (inLen % blockSize);
  outLen = inLen + pad;
  uint8_t* out = new uint8_t[outLen];
  memcpy(out, in, inLen);
  for (size_t i = 0; i < pad; ++i) out[inLen + i] = (uint8_t)pad;
  return out;
}

String encryptJson(const String& json) {
  // Generate random IV
  uint8_t iv[IV_SIZE];
  esp_fill_random(iv, IV_SIZE);

  // PKCS7 padding
  const uint8_t* input = (const uint8_t*)json.c_str();
  size_t inLen = json.length();
  size_t paddedLen;
  uint8_t* padded = pkcs7_pad(input, inLen, 16, paddedLen);

  uint8_t* cipher = new uint8_t[paddedLen];

  mbedtls_aes_context aes;
  mbedtls_aes_init(&aes);
  mbedtls_aes_setkey_enc(&aes, aesKey, 128);

  uint8_t iv_copy[IV_SIZE];
  memcpy(iv_copy, iv, IV_SIZE);
  mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, paddedLen, iv_copy, padded, cipher);
  mbedtls_aes_free(&aes);
  delete[] padded;

  // Base64 encode IV and ciphertext
  String iv_b64 = base64Encode(iv, IV_SIZE);
  String ct_b64 = base64Encode(cipher, paddedLen);
  delete[] cipher;

  // Create JSON output
  StaticJsonDocument<512> doc;
  doc["iv"] = iv_b64;
  doc["ciphertext"] = ct_b64;
  String out;
  serializeJson(doc, out);
  return out;
}

void connectWiFi() {
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("🔌 Connecting WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
    digitalWrite(INDICATOR_LED, !digitalRead(INDICATOR_LED));  // blink LED
  }
  Serial.println("\n✅ WiFi Connected! IP: " + WiFi.localIP().toString());
  digitalWrite(INDICATOR_LED, HIGH);
}

// ---------------------- SENSOR CALIBRATION ----------------------
void calibrateSensor() {
  float tempSum = 0, humiditySum = 0;
  int valid = 0;
  Serial.println("🔧 Calibrating sensor...");

  for (int i = 0; i < CALIBRATION_READINGS; i++) {
    float t = sensor.readTemperature();
    float h = sensor.readHumidity();
    if (!isnan(t) && !isnan(h)) {
      tempSum += t;
      humiditySum += h;
      valid++;
    }
    delay(1000);
  }

  if (valid > 0) {
    float avgT = tempSum / valid;
    float avgH = humiditySum / valid;

    if (abs(avgT - lastAvgTemp) > 1.0) {
      tempOffset += (avgT - lastAvgTemp);
      lastAvgTemp = avgT;
    }
    if (abs(avgH - lastAvgHumidity) > 3.0) {
      humidityOffset += (avgH - lastAvgHumidity);
      lastAvgHumidity = avgH;
    }

    Serial.printf("✅ Calibration done: Temp offset %.2f, Humidity offset %.2f\n", tempOffset, humidityOffset);
  } else {
    Serial.println("⚠️ Calibration failed: no valid readings.");
  }
}

float getCalibratedTemp() {
  return sensor.readTemperature() - tempOffset;
}
float getCalibratedHum() {
  return sensor.readHumidity() - humidityOffset;
}

// ---------------------- HTTP POST ----------------------
void sendToServer(String encryptedJson) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("⚠️ WiFi not connected. Reconnecting...");
    connectWiFi();
  }

  HTTPClient http;
  http.begin(SERVER_URL);
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(encryptedJson);
  //Serial.printf("📡 Data sent | HTTP Code: %d\n", code);
  Serial.printf("📡 Data sent \n", code);
  if (code > 0) Serial.println(http.getString());
  http.end();
}

// ---------------------- MAIN SETUP ----------------------
void setup() {
  Serial.begin(115200);
  pinMode(INDICATOR_LED, OUTPUT);
  digitalWrite(INDICATOR_LED, LOW);
  sensor.begin();
  connectWiFi();
  calibrateSensor();
  Serial.println("🌡️ Secure IoT Monitoring Started!");
}

// ---------------------- MAIN LOOP ----------------------
void loop() {
  float t = getCalibratedTemp();
  float h = getCalibratedHum();

  if (isnan(t) || isnan(h)) {
    Serial.println("⚠️ Sensor read failed!");
    delay(2000);
    return;
  }

  StaticJsonDocument<256> doc;
  doc["team_number"] = "01";
  doc["temperature"] = t;
  doc["humidity"] = h;
  doc["timestamp"] = millis() / 1000;
  String json;
  serializeJson(doc, json);

  String encryptedPayload = encryptJson(json);
  sendToServer(encryptedPayload);

  digitalWrite(INDICATOR_LED, HIGH);
  delay(500);
  digitalWrite(INDICATOR_LED, LOW);

  Serial.printf("🌡️ Sent: Temp=%.2f°C Humidity=%.2f%%\n", t, h);
  delay(POST_INTERVAL);
}
