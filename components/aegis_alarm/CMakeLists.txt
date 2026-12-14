idf_component_register(
    SRCS "aegis_alarm.c"
    INCLUDE_DIRS "."
    REQUIRES
        aegis_common
        aegis_config
        aegis_output
        driver
        freertos
        log
)
