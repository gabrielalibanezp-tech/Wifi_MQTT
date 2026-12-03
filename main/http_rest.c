#include "http_rest.h"

#include <string.h>

#include "cJSON.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "wifi_sta.h"

static const char *TAG = "HTTP_REST";

static esp_err_t log_response(esp_http_client_event_t *event)
{
    if (event->event_id == HTTP_EVENT_ON_DATA && event->data != NULL &&
        event->data_len > 0) {
        ESP_LOGI(TAG, "Response: %.*s", event->data_len, (const char *)event->data);
    }
    return ESP_OK;
}

static void report_http_result(esp_http_client_handle_t client, esp_err_t err)
{
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTP request failed: %s", esp_err_to_name(err));
        return;
    }

    int status_code = esp_http_client_get_status_code(client);
    if (status_code < 200 || status_code >= 300) {
        ESP_LOGE(TAG, "HTTP request returned status %d", status_code);
        return;
    }
    ESP_LOGI(TAG, "HTTP request succeeded (status %d)", status_code);
}

void http_rest_get_weather(const char *url)
{
    if (url == NULL || url[0] == '\0') {
        ESP_LOGE(TAG, "Weather API URL is empty");
        return;
    }

    esp_http_client_config_t config = {
        .url = url,
        .method = HTTP_METHOD_GET,
        .event_handler = log_response,
        .timeout_ms = 15000,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        ESP_LOGE(TAG, "Could not create HTTP client");
        return;
    }

    esp_err_t err = esp_http_client_perform(client);
    report_http_result(client, err);
    esp_http_client_cleanup(client);
}

void http_rest_post_enrollment(const char *url, const char *student_id)
{
    if (url == NULL || url[0] == '\0' || student_id == NULL || student_id[0] == '\0') {
        ESP_LOGE(TAG, "Enrollment URL and student ID must not be empty");
        return;
    }

    /* Datos del dispositivo para el registro */
    char mac_str[18] = {0};
    wifi_get_mac_str(mac_str, sizeof(mac_str));
    int current_rssi = wifi_get_rssi();

    cJSON *body = cJSON_CreateObject();
    if (body == NULL ||
        !cJSON_AddStringToObject(body, "mac_address", mac_str) ||
        !cJSON_AddStringToObject(body, "student_id", student_id) ||
        !cJSON_AddStringToObject(body, "firmware_version", "v1.0.0-lab") ||
        !cJSON_AddNumberToObject(body, "rssi_dbm", current_rssi)) {
        ESP_LOGE(TAG, "Could not create enrollment request JSON");
        cJSON_Delete(body);
        return;
    }
    char *payload = cJSON_PrintUnformatted(body);
    cJSON_Delete(body);
    if (payload == NULL) {
        ESP_LOGE(TAG, "Could not serialize enrollment request JSON");
        return;
    }
    ESP_LOGI(TAG, "Enrollment POST body: %s", payload);

    esp_http_client_config_t config = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .event_handler = log_response,
        .timeout_ms = 15000,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        ESP_LOGE(TAG, "Could not create HTTP client");
        cJSON_free(payload);
        return;
    }

    esp_err_t err = esp_http_client_set_header(client, "Content-Type", "application/json");
    if (err == ESP_OK) {
        err = esp_http_client_set_post_field(client, payload, (int)strlen(payload));
    }
    if (err == ESP_OK) {
        err = esp_http_client_perform(client);
    }
    report_http_result(client, err);
    esp_http_client_cleanup(client);
    cJSON_free(payload);
}
