/*
 * plataforma.h - De donde salen las variables que se envian a la nube.
 *
 * main.c no sabe si corre en la placa o en el PC. Este archivo declara lo
 * unico que cambia entre los dos:
 *   plataforma_esp32c6.c   sensor de temperatura del chip, RSSI del Wi-Fi y
 *                          memoria libre, medidos en el ESP32-C6
 *   plataforma_simulada.c  los mismos valores generados en el PC (target linux
 *                          de ESP-IDF), para probar sin placa
 */
#pragma once

#include <stdint.h>
#include "esp_err.h"

// Prepara el sensor de temperatura (en la simulacion, el generador).
esp_err_t plataforma_iniciar(void);

// Una lectura cruda del sensor de temperatura, en grados C. main.c pide
// varias seguidas y se queda con la mediana.
esp_err_t plataforma_leer_temperatura(float *celsius);

// Intensidad de la senal Wi-Fi del punto de acceso, en dBm (negativo).
esp_err_t plataforma_leer_rssi(int *dbm);

// Memoria RAM libre, en KiB.
uint32_t plataforma_memoria_libre_kib(void);

// Milisegundos desde el arranque (para medir cuanto tarda cada peticion).
int64_t plataforma_ms(void);

// Imprime la IP recibida, como la practica "ESP32: Conexiones WIFI".
void plataforma_mostrar_ip(void);
