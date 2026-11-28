idf_component_register(
    SRCS "rv_settings.c" "rv_night.c"
    INCLUDE_DIRS "include"
    REQUIRES nvs_flash
)
