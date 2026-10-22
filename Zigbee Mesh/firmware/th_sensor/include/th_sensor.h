/*
 * th_sensor: lectura de temperatura y humedad para la práctica Zigbee Mesh.
 *
 * El tipo de sensor se elige en menuconfig ("Sensor de temperatura y humedad"):
 * DHT11, DHT22 o sensor interno del chip con humedad simulada.
 */

#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Inicializa el sensor configurado por Kconfig.
 *
 * @return ESP_OK si el sensor quedó listo.
 */
esp_err_t th_sensor_init(void);

/**
 * @brief Lee temperatura (°C) y humedad relativa (%HR).
 *
 * Con DHT reintenta hasta 3 veces si falla el checksum o el tiempo de respuesta.
 *
 * @param[out] temp_c  Temperatura en grados Celsius.
 * @param[out] hum_pct Humedad relativa en porcentaje.
 * @return ESP_OK si la lectura es válida.
 */
esp_err_t th_sensor_read(float *temp_c, float *hum_pct);

#ifdef __cplusplus
}
#endif
