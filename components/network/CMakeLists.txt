idf_component_register(
    SRCS "rv_net.c"
    INCLUDE_DIRS "include"
    REQUIRES esp32_c5_touch_lcd_2_8 esp_wifi esp_netif esp_event settings clock
)
