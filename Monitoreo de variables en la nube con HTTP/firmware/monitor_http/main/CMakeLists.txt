# El mismo main.c se compila para la placa (esp32c6) y para la simulacion en
# el PC (target linux de ESP-IDF). Solo cambia de donde salen las variables:
#   plataforma_esp32c6.c  -> sensor de temperatura del chip, RSSI y memoria reales
#   plataforma_simulada.c -> los mismos valores, generados en el PC
idf_build_get_property(target IDF_TARGET)

set(requires nvs_flash esp_event esp_netif esp_http_client protocol_examples_common)

if(${target} STREQUAL "linux")
    set(plataforma "plataforma_simulada.c")
    list(APPEND requires esp_stubs)
else()
    set(plataforma "plataforma_esp32c6.c")
    list(APPEND requires esp_wifi esp_driver_tsens esp_timer)
endif()

idf_component_register(SRCS "main.c" "${plataforma}"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES ${requires})

if(${target} STREQUAL "linux")
    target_link_libraries(${COMPONENT_LIB} PRIVATE m)   # sinf() de la simulacion
endif()
