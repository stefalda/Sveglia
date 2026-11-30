idf_component_register(
    SRCS "rv_weather.c"
    INCLUDE_DIRS "include"
    REQUIRES esp32_c5_touch_lcd_2_8 settings network esp_http_client esp-tls mbedtls json nvs_flash
)
