idf_component_register(
    SRCS "aegis_eth.c"
    INCLUDE_DIRS "."
    REQUIRES
        aegis_config
        driver
        esp_eth
        esp_event
        esp_netif
)
