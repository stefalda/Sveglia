idf_component_register(
    SRCS "rv_ui.c" "rv_strings.c"
    INCLUDE_DIRS "include"
    REQUIRES esp32_c5_touch_lcd_2_8 lvgl__lvgl board clock alarm sensors network settings audio
)
