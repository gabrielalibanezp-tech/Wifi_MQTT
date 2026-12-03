#include "wifi_sta.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "nvs_flash.h"

static const char *TAG = "WIFI_STA";

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAILED_BIT    BIT1

static bool s_netif_initialized;
static bool s_wifi_initialized;
static bool s_wifi_started;
static bool s_handlers_registered;
static esp_netif_t *s_station_netif;
static EventGroupHandle_t s_wifi_event_group;
static esp_event_handler_instance_t s_wifi_handler;
static esp_event_handler_instance_t s_ip_handler;

static esp_err_t wifi_prepare(void)
{
    esp_err_t err;

    err = nvs_flash_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }

    if (!s_netif_initialized) {
        err = esp_netif_init();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            return err;
        }
        err = esp_event_loop_create_default();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            return err;
        }
        s_station_netif = esp_netif_create_default_wifi_sta();
        if (s_station_netif == NULL) {
            return ESP_ERR_NO_MEM;
        }
        s_netif_initialized = true;
    }

    if (!s_wifi_initialized) {
        wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
        err = esp_wifi_init(&config);
        if (err != ESP_OK) {
            return err;
        }
        s_wifi_initialized = true;
    }

    if (!s_wifi_started) {
        err = esp_wifi_set_mode(WIFI_MODE_STA);
        if (err != ESP_OK) {
            return err;
        }
        err = esp_wifi_start();
        if (err != ESP_OK) {
            return err;
        }
        s_wifi_started = true;
    }

    return ESP_OK;
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    (void)arg;
    (void)event_data;

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "Disconnected from access point");
        if (s_wifi_event_group != NULL) {
            xEventGroupSetBits(s_wifi_event_group, WIFI_FAILED_BIT);
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = event_data;
        ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

static esp_err_t register_wifi_handlers(void)
{
    if (s_handlers_registered) {
        return ESP_OK;
    }

    esp_err_t err = esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL, &s_wifi_handler);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL, &s_ip_handler);
    if (err != ESP_OK) {
        esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, s_wifi_handler);
        return err;
    }

    s_handlers_registered = true;
    return ESP_OK;
}

void wifi_scan_networks(void)
{
    esp_err_t err = wifi_prepare();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi initialization failed: %s", esp_err_to_name(err));
        return;
    }

    wifi_scan_config_t scan_config = {0};
    err = esp_wifi_scan_start(&scan_config, true);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi scan failed: %s", esp_err_to_name(err));
        return;
    }

    uint16_t count = 0;
    err = esp_wifi_scan_get_ap_num(&count);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not read scan result count: %s", esp_err_to_name(err));
        return;
    }
    if (count == 0) {
        ESP_LOGI(TAG, "No access points found");
        return;
    }

    wifi_ap_record_t *records = calloc(count, sizeof(*records));
    if (records == NULL) {
        ESP_LOGE(TAG, "Not enough memory for Wi-Fi scan results");
        return;
    }

    err = esp_wifi_scan_get_ap_records(&count, records);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not read scan results: %s", esp_err_to_name(err));
        free(records);
        return;
    }

    ESP_LOGI(TAG, "Found %u access point(s):", (unsigned)count);
    for (uint16_t i = 0; i < count; ++i) {
        ESP_LOGI(TAG, "%u: %.*s (RSSI %d dBm, channel %u, auth %d)",
                 (unsigned)(i + 1), (int)sizeof(records[i].ssid), records[i].ssid,
                 records[i].rssi, records[i].primary, records[i].authmode);
    }
    free(records);
}

esp_err_t wifi_init_sta(const char *ssid, const char *password)
{
    if (ssid == NULL || password == NULL ||
        strlen(ssid) == 0 || strlen(ssid) > sizeof(((wifi_config_t *)0)->sta.ssid) ||
        strlen(password) > sizeof(((wifi_config_t *)0)->sta.password)) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = wifi_prepare();
    if (err != ESP_OK) {
        return err;
    }

    if (s_wifi_event_group == NULL) {
        s_wifi_event_group = xEventGroupCreate();
        if (s_wifi_event_group == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }
    err = register_wifi_handlers();
    if (err != ESP_OK) {
        return err;
    }

    wifi_config_t wifi_config = {0};
    memcpy(wifi_config.sta.ssid, ssid, strlen(ssid));
    memcpy(wifi_config.sta.password, password, strlen(password));

    err = esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    if (err != ESP_OK) {
        return err;
    }
    xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAILED_BIT);

    err = esp_wifi_connect();
    if (err != ESP_OK) {
        return err;
    }

    EventBits_t bits = xEventGroupWaitBits(
        s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAILED_BIT, pdTRUE, pdFALSE,
        pdMS_TO_TICKS(30000));
    if ((bits & WIFI_CONNECTED_BIT) != 0) {
        return ESP_OK;
    }
    if ((bits & WIFI_FAILED_BIT) != 0) {
        return ESP_FAIL;
    }
    return ESP_ERR_TIMEOUT;
}

void wifi_get_mac_str(char *buffer, size_t buffer_size)
{
    if (buffer == NULL || buffer_size == 0) {
        return;
    }

    uint8_t mac[6];
    esp_err_t err = esp_wifi_get_mac(WIFI_IF_STA, mac);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not read station MAC address: %s", esp_err_to_name(err));
        buffer[0] = '\0';
        return;
    }
    snprintf(buffer, buffer_size, "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

int8_t wifi_get_rssi(void)
{
    wifi_ap_record_t record;
    esp_err_t err = esp_wifi_sta_get_ap_info(&record);
    if (err != ESP_OK) {
        return INT8_MIN;
    }
    return record.rssi;
}
