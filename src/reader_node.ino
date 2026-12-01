// Reader node: ESP32 + HW-147C (Si512 over SPI). Tap a tag -> POST {"reader","uid"} to the server.
// PlatformIO installs MFRC522 and its dependencies. Board: ESP32 Dev Module.
//
// Wiring (SPI mode: switch 1 away from ON, switch 2 toward ON):
//   VCC -> 3V3   GND -> GND   SCK -> GPIO18   MISO -> GPIO19   MOSI -> GPIO23   SS -> GPIO27
//
// LED: 1 long blink = known teacher, 2 short = tag recorded but not assigned yet, 5 fast = failed.
#include <WiFi.h>
#include <HTTPClient.h>
#include "si512_reader.h"
#if __has_include("reader_config.h")
#include "reader_config.h"
#endif

// ---- edit these per node (or override in src/reader_config.h) ----
#ifndef TRACKER_WIFI_SSID
#define TRACKER_WIFI_SSID "DemoAP"
#define TRACKER_WIFI_PASS "changeme"
#define TRACKER_SERVER_URL "http://192.168.43.100:8000/api/scan"
#endif
#ifndef TRACKER_READER_ID
#define TRACKER_READER_ID "CC101"
#endif
const char* WIFI_SSID = TRACKER_WIFI_SSID;
const char* WIFI_PASS = TRACKER_WIFI_PASS;
const char* SERVER_URL = TRACKER_SERVER_URL;
const char* READER_KEY = "reader-demo-key";                      // same as READER_KEY on the server
const char* READER_ID  = TRACKER_READER_ID;                      // unique per node

const int LED = 2;
Si512Reader nfc;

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
  connectWifi();
  if (WiFi.status() == WL_CONNECTED) Serial.println(WiFi.localIP());
  Serial.println(WiFi.status() == WL_CONNECTED ? "Ready" : "WiFi failed, will retry on next tap");
}

void loop() {
  if (nfc.selectCard() != MFRC522::STATUS_OK) {
    delay(30);
    return;
  }
  char hex[21] = {0};  // Up to 10 UID bytes.
  for (byte i = 0; i < nfc.uid.size; ++i) {
    snprintf(hex + 2 * i, 3, "%02X", nfc.uid.uidByte[i]);
  }
  nfc.PICC_HaltA();

  // Throttle repeated reads while a card stays near the antenna: send once, then wait 3 s.
  static String lastUid;
  static uint32_t lastRead = 0;
  bool repeat = lastUid == hex && millis() - lastRead < 3000;
  lastUid = hex;
  lastRead = millis();
  if (!repeat) sendScan(hex);
}
