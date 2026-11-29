idf_component_register(
    SRCS "rv_audio.c" "sounds/rv_sounds.c"
    INCLUDE_DIRS "include" "sounds"
    REQUIRES esp32_c5_touch_lcd_2_8 esp_codec_dev
)
