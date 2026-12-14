idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES
        aegis_alarm
        aegis_config
        aegis_eth
        aegis_mqtt
)
