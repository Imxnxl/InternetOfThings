# The following lines of boilerplate have to be in your project's CMakeLists
# in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

# Componentes compartidos por los 3 roles (carpetas hermanas dentro de firmware/)
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../th_sensor"
    "${CMAKE_CURRENT_LIST_DIR}/../alarm_timer"
    "${CMAKE_CURRENT_LIST_DIR}/../switch_driver")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

list(PREPEND SDKCONFIG_DEFAULTS "../sdkconfig.mbedtls_minimal" "sdkconfig.defaults")

set(COMPONENTS main)

project(coordinator)
