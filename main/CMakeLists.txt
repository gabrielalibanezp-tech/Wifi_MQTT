idf_component_register(SRCS "main.c" "wifi_sta.c" "http_rest.c"
                    INCLUDE_DIRS "."
                    REQUIRES esp_event esp_http_client esp_netif esp_wifi cjson nvs_flash)
