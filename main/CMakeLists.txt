idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES board settings clock audio alarm sensors presence network ui esp_app_format
)
