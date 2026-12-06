#pragma once

#define TRACKER_WIFI_SSID "Your hotspot name"
#define TRACKER_WIFI_PASS "Your hotspot password"
// Fallback URL if UDP auto-discovery (port 8001) is unavailable:
#define TRACKER_SERVER_URL "http://PC_IPV4:8000/api/scan"
// Optional per-node ID override (defaults to "CC101" in src/reader_node.ino):
// #define TRACKER_READER_ID "CCIT_OFFICE"
