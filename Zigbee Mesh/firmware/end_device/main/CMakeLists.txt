# switch_driver se incluye por su Kconfig (CONFIG_GPIO_EXT1_WAKEUP_SOURCE)
idf_component_register(SRC_DIRS "."
                       PRIV_INCLUDE_DIRS "."
                       PRIV_REQUIRES vfs nvs_flash esp_timer esp_driver_gpio alarm_timer switch_driver th_sensor)
