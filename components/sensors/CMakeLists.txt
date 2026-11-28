idf_component_register(
    SRCS "rv_sensors.c"
    INCLUDE_DIRS "include"
    REQUIRES esp32_c5_touch_lcd_2_8 esp_driver_i2c
)

if(CONFIG_RV_ENABLE_BH1750)
    target_compile_definitions(${COMPONENT_LIB} PUBLIC RV_ENABLE_BH1750=1)
endif()
