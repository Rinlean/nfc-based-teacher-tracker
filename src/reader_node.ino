// Reader node: ESP32 + PN532 (I2C). Tap a tag -> POST {"reader","uid"} to the server.
// PlatformIO installs Adafruit PN532 and its dependencies. Board: ESP32 Dev Module.
//
// Wiring (module set to I2C mode, check the switches/jumpers on your board's silkscreen):
//   PN532 VCC -> 3V3   GND -> GND   SDA -> GPIO21   SCL -> GPIO22
//   PN532 IRQ -> GPIO4
//   RST: leave unconnected (not needed, the PN532 resets itself at power-on)
//
// LED: 1 long blink = known teacher, 2 short = tag recorded but not assigned yet, 5 fast = failed.
#include <WiFi.h>
#include <HTTPClient.h>
#ifdef USE_SI512
#include "si512_reader.h"
#if __has_include("reader_config.h")
#include "reader_config.h"
#endif
#else
#include <Adafruit_PN532.h>
#include <Wire.h>
#include <driver/gpio.h>
#endif

// ---- edit these per node ----
#ifndef TRACKER_WIFI_SSID
#define TRACKER_WIFI_SSID "DemoAP"
#define TRACKER_WIFI_PASS "changeme"
#define TRACKER_SERVER_URL "http://192.168.43.100:8000/api/scan"
#endif
const char* WIFI_SSID = TRACKER_WIFI_SSID;
const char* WIFI_PASS = TRACKER_WIFI_PASS;
const char* SERVER_URL = TRACKER_SERVER_URL;
const char* READER_KEY = "reader-demo-key";                      // same as READER_KEY on the server
const char* READER_ID  = "CC101";                                // unique per node

const int LED = 2;
#ifdef USE_SI512
Si512Reader nfc;
#elif defined(PN532_USE_SPI)
// Classic ESP32 hardware SPI: SCK 18, MISO 19, MOSI 23, SS 27.
const int READER_SS = 27;
Adafruit_PN532 nfc(READER_SS, &SPI);
#else
const int PN532_IRQ = 4, PN532_RESET = 5;
Adafruit_PN532 nfc(PN532_IRQ, PN532_RESET);
#endif

void blink(int n, int ms) {
  for (int i = 0; i < n; i++) {
    digitalWrite(LED, HIGH); delay(ms);
    digitalWrite(LED, LOW);  delay(ms);
  }
}

void connectWifi() {
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  for (int i = 0; i < 30 && WiFi.status() != WL_CONNECTED; i++) delay(500);  // 15 s max
}

void sendScan(const char* uid) {
  if (WiFi.status() != WL_CONNECTED) connectWifi();
  // shortcut: a scan made while offline is dropped (LED says so), re-tap; add a RAM queue if the AP is flaky
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Scan dropped: Wi-Fi unavailable. Re-tap after connecting.");
    blink(5, 80);
    return;
  }

  HTTPClient http;
  http.setTimeout(3000);  // a dead server must not freeze the reader
  http.begin(SERVER_URL);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-Reader-Key", READER_KEY);
  String body = String("{\"reader\":\"") + READER_ID + "\",\"uid\":\"" + uid + "\"}";
  int code = http.POST(body);
  String res = code > 0 ? http.getString() : "";
  http.end();

  Serial.printf("%s -> HTTP %d %s\n", uid, code, res.c_str());
  if (code != 200) blink(5, 80);
  else if (res.indexOf("\"known\":true") >= 0) blink(1, 400);  // server sends compact JSON
  else blink(2, 120);
}

void setup() {
  Serial.begin(115200);
  pinMode(LED, OUTPUT);
  nfc.begin();
#ifndef USE_SI512
  if (!nfc.getFirmwareVersion()) {
#ifdef PN532_USE_SPI
    Serial.println("PN532 did not respond over SPI");
    // Si512 and MFRC522 use an MSB-first register protocol on the same SPI pins.
    SPI.beginTransaction(SPISettings(500000, MSBFIRST, SPI_MODE0));
    Serial.print("Reader VersionReg:");
    for (int sample = 0; sample < 3; ++sample) {
      digitalWrite(READER_SS, LOW);
      SPI.transfer(0x80 | (0x37 << 1));  // read VersionReg
      uint8_t version = SPI.transfer(0);
      digitalWrite(READER_SS, HIGH);
      Serial.printf(" 0x%02X", version);
    }
    SPI.endTransaction();
    Serial.println();
#else
    Serial.println("PN532 not found: check wiring and the I2C mode switch");
    Serial.printf("I2C line levels: SDA(GPIO21)=%d SCL(GPIO22)=%d\n",
                  gpio_get_level(GPIO_NUM_21), gpio_get_level(GPIO_NUM_22));
    Wire.beginTransmission(PN532_I2C_ADDRESS);
    uint8_t result = Wire.endTransmission();
    Serial.printf("I2C probe 0x24: %s (Wire code %u)\n",
                  result == 0 ? "ACK" : "failed", result);
#endif
    while (true) { blink(3, 100); delay(1000); }
  }
#ifdef PN532_USE_SPI
  Serial.println("PN532 detected over SPI");
#endif
  nfc.SAMConfig();
#endif
  connectWifi();
  if (WiFi.status() == WL_CONNECTED) Serial.println(WiFi.localIP());
  Serial.println(WiFi.status() == WL_CONNECTED ? "Ready" : "WiFi failed, will retry on next tap");
}

void loop() {
#ifdef USE_SI512
  if (nfc.selectCard() != MFRC522::STATUS_OK) {
    delay(30);
    return;
  }
  char hex[21] = {0};  // Up to 10 UID bytes.
  for (byte i = 0; i < nfc.uid.size; ++i) {
    snprintf(hex + 2 * i, 3, "%02X", nfc.uid.uidByte[i]);
  }
  nfc.PICC_HaltA();
  sendScan(hex);
#else
  uint8_t uid[7], len;
  if (!nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &len, 500)) return;

  char hex[15] = {0};  // 7 bytes -> 14 hex chars + NUL
  for (uint8_t i = 0; i < len; i++) sprintf(hex + 2 * i, "%02X", uid[i]);

  // a card resting on the reader reads every ~500 ms: send once, then again only after it's lifted for 3 s
  static String lastUid;
  static uint32_t lastRead = 0;
  bool repeat = lastUid == hex && millis() - lastRead < 3000;
  lastUid = hex;
  lastRead = millis();
  if (!repeat) sendScan(hex);
#endif
}
