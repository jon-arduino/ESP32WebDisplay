#pragma once
#include <WiFi.h>
#define ESP_OK 0
#define WIFI_IF_AP 1
struct wifi_config_t { struct { unsigned char ssid[32]; unsigned char ssid_len; } ap; };
inline int esp_wifi_get_mode(wifi_mode_t *) { return 1; }
inline int esp_wifi_get_config(int, wifi_config_t *) { return 1; }
