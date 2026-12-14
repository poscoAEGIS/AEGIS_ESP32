idf_component_register(
    SRCS "aegis_output.c"
    INCLUDE_DIRS "."
    REQUIRES
        aegis_config
        driver
        log
)
