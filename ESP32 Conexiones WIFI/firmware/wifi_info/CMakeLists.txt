# Proyecto ESP-IDF: conexion Wi-Fi y lectura de la configuracion IP
cmake_minimum_required(VERSION 3.22)

# Linea pedida en la practica: agrega el componente protocol_examples_common,
# que trae example_connect() y la configuracion Wi-Fi en menuconfig.
set(EXTRA_COMPONENT_DIRS $ENV{IDF_PATH}/examples/common_components/protocol_examples_common)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(wifi_info)
