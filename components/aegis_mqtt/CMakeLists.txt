idf_component_register(
    SRCS "aegis_mqtt.c"
    INCLUDE_DIRS "."
    REQUIRES
        aegis_alarm
        aegis_common
        aegis_config
        aegis_eth
        esp_event
        json
        log
        mqtt
)
