#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

void wifi_scan_networks(void);
esp_err_t wifi_init_sta(const char *ssid, const char *password);
void wifi_get_mac_str(char *buffer, size_t buffer_size);
int8_t wifi_get_rssi(void);
