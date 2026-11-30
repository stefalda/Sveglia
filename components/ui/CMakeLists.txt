idf_component_register(
    SRCS "rv_ui.c" "rv_strings.c"
         "fonts/rv_font_14.c" "fonts/rv_font_16.c" "fonts/rv_font_20.c"
         "fonts/rv_font_28.c" "fonts/rv_font_48.c" "fonts/rv_font_64.c"
         "fonts/rv_icons_16.c" "fonts/rv_icons_20.c" "fonts/rv_icons_28.c"
    INCLUDE_DIRS "include"
    REQUIRES esp32_c5_touch_lcd_2_8 lvgl__lvgl board clock alarm sensors network settings audio knock weather esp_app_format esp_timer
)
