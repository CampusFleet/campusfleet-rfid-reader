idf_component_register(
    SRCS "main.c" "config.c" "identity.c" "wifi.c" "clock.c" "taps.c" "reader.c" "uplink.c" "link.c" "feedback.c"
    INCLUDE_DIRS "."
    REQUIRES cf_setup
    PRIV_REQUIRES nvs_flash esp_wifi esp_netif esp_event esp_timer esp_http_client esp-tls mbedtls json
                  esp_driver_uart esp_driver_gpio esp_driver_spi esp_app_format
)
