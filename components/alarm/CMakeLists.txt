idf_component_register(
    SRCS "rv_alarm.c" "rv_alarm_core.c"
    INCLUDE_DIRS "include"
    REQUIRES nvs_flash audio clock settings
)
