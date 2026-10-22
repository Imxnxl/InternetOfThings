idf_component_register(SRCS "src/th_sensor.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_driver_tsens esp_driver_gpio esp_timer
)
