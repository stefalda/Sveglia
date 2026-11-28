idf_component_register(
    SRCS "rv_board.c"
    INCLUDE_DIRS "include"
    REQUIRES esp32_c5_touch_lcd_2_8 settings clock sensors presence esp_timer
)
