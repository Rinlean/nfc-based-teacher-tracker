// Reader node: ESP32 + HW-147C or RFID-RC522 (Si512/MFRC522 over SPI). Tap a tag -> POST {"reader","uid"} to the server.
// PlatformIO installs MFRC522 and its dependencies. Board: ESP32 Dev Module.
//
// Wiring (HW-147C SPI switches: 1 away from ON, 2 toward ON; RC522 labels SS as SDA and wires RST -> GPIO22):
//   VCC/3.3V -> 3V3   GND -> GND   SCK -> GPIO18   MISO -> GPIO19   MOSI -> GPIO23   SS/SDA -> GPIO27   RST -> GPIO22 (RC522)
//
// LED: 1 long blink = known teacher, 2 short = tag recorded but not assigned yet, 5 fast = failed.
#include <WiFi.h>
#include <WiFiUdp.h>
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
const uint16_t DISCOVERY_PORT = 8001;
const char* DISCOVERY_PING = "TEACHER_TRACKER_DISCOVER";
String serverUrl = SERVER_URL;
bool serverDiscovered = false;
Si512Reader nfc;

void blink(int n, int ms) {
  for (int i = 0; i < n; i++) {
    digitalWrite(LED, HIGH); delay(ms);
    digitalWrite(LED, LOW);  delay(ms);
  }
}

void connectWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(READER_ID);
  WiFi.setSleep(false);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  for (int i = 0; i < 30 && WiFi.status() != WL_CONNECTED; i++) delay(500);  // 15 s max
}

bool discoverServer(uint32_t timeoutMs = 1500) {
  if (WiFi.status() != WL_CONNECTED) return false;
  WiFiUDP udp;
  if (!udp.begin(0)) return false;

  const uint32_t deadline = millis() + timeoutMs;
  uint32_t lastSend = 0;
  while ((int32_t)(deadline - millis()) > 0) {
    if (lastSend == 0 || millis() - lastSend >= 400) {
      const IPAddress targets[2] = {WiFi.broadcastIP(), IPAddress(255, 255, 255, 255)};
      for (const IPAddress& ip : targets) {
        udp.beginPacket(ip, DISCOVERY_PORT);
        udp.write(reinterpret_cast<const uint8_t*>(DISCOVERY_PING), strlen(DISCOVERY_PING));
        udp.endPacket();
      }
      lastSend = millis();
    }
    const int len = udp.parsePacket();
    if (len > 0) {
      char buf[64] = {0};
      const int n = udp.read(buf, sizeof(buf) - 1);
      buf[n > 0 ? n : 0] = '\0';
      if (strncmp(buf, "TEACHER_TRACKER:", 16) == 0) {
        const int port = atoi(buf + 16);
        if (port > 0 && port <= 65535) {
          serverUrl = "http://" + udp.remoteIP().toString() + ":" + String(port) + "/api/scan";
          serverDiscovered = true;
          Serial.printf("Discovered server: %s\n", serverUrl.c_str());
          udp.stop();
          return true;
        }
      }
    }
    delay(20);
  }
  udp.stop();
  return false;
}

int postScan(const String& body, String& res) {
  HTTPClient http;
  http.setTimeout(3000);  // a dead server must not freeze the reader
  http.begin(serverUrl);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-Reader-Key", READER_KEY);
  const int code = http.POST(body);
  res = code > 0 ? http.getString() : "";
  http.end();
  return code;
}

void sendScan(const char* uid) {
  if (WiFi.status() != WL_CONNECTED) connectWifi();
  // shortcut: a scan made while offline is dropped (LED says so), re-tap; add a RAM queue if the AP is flaky
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Scan dropped: Wi-Fi unavailable. Re-tap after connecting.");
    blink(5, 80);
    return;
  }

  if (!serverDiscovered) discoverServer(1000);

  String body = String("{\"reader\":\"") + READER_ID + "\",\"uid\":\"" + uid + "\"}";
  String res;
  int code = postScan(body, res);
  if (code <= 0 && discoverServer(1500)) {
    code = postScan(body, res);
  }

  Serial.printf("%s -> HTTP %d %s\n", uid, code, res.c_str());
  if (code != 200) blink(5, 80);
  else if (res.indexOf("\"known\":true") >= 0) blink(1, 400);  // server sends compact JSON
  else blink(2, 120);
}

void setup() {
  Serial.begin(115200);
  pinMode(LED, OUTPUT);
  nfc.begin();
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
    Serial.printf("WiFi disconnected (reason %u)\n", info.wifi_sta_disconnected.reason);
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  connectWifi();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println(WiFi.localIP());
    discoverServer(1500);
  }
  Serial.printf("Reader ID: %s -> %s\n", READER_ID, serverUrl.c_str());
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

  // Throttle repeated reads while a card stays near the antenna: send once, then wait 1 s.
  static String lastUid;
  static uint32_t lastSent = 0;
  if (lastUid == hex && millis() - lastSent < 1000) return;
  lastUid = hex;
  lastSent = millis();
  sendScan(hex);
}
