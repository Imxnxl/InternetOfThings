/*
 * plataforma_esp32c6.c - Variables medidas en el ESP32-C6.
 *
 *   Temperatura  sensor integrado en el chip (driver temperature_sensor,
 *                componente esp_driver_tsens). Mide el silicio, no el aire:
 *                con el Wi-Fi encendido marca unos grados mas que el ambiente.
 *   RSSI         esp_wifi_sta_get_ap_info(): senal del punto de acceso.
 *   Memoria      esp_get_free_heap_size(): RAM libre.
 */
#include <stdio.h>
#include "plataforma.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "driver/temperature_sensor.h"

// Rango de medida del sensor: -10 a 80 C cubre una placa en interiores.
#define TEMPERATURA_MINIMA_SENSOR_C  -10
#define TEMPERATURA_MAXIMA_SENSOR_C   80

static temperature_sensor_handle_t sensor_de_temperatura;

esp_err_t plataforma_iniciar(void)
{
    temperature_sensor_config_t configuracion =
        TEMPERATURE_SENSOR_CONFIG_DEFAULT(TEMPERATURA_MINIMA_SENSOR_C, TEMPERATURA_MAXIMA_SENSOR_C);
    esp_err_t resultado = temperature_sensor_install(&configuracion, &sensor_de_temperatura);
    if (resultado == ESP_OK) {
        resultado = temperature_sensor_enable(sensor_de_temperatura);
    }
    return resultado;
}

esp_err_t plataforma_leer_temperatura(float *celsius)
{
    return temperature_sensor_get_celsius(sensor_de_temperatura, celsius);
}

esp_err_t plataforma_leer_rssi(int *dbm)
{
    wifi_ap_record_t punto_de_acceso;
    esp_err_t resultado = esp_wifi_sta_get_ap_info(&punto_de_acceso);
    if (resultado == ESP_OK) {
        *dbm = punto_de_acceso.rssi;
    }
    return resultado;
}

uint32_t plataforma_memoria_libre_kib(void)
{
    return esp_get_free_heap_size() / 1024;
}

int64_t plataforma_ms(void)
{
    return esp_timer_get_time() / 1000;
}

// Codigo de la practica "ESP32: Conexiones WIFI": IP de la interfaz Wi-Fi.
void plataforma_mostrar_ip(void)
{
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (netif == NULL) {
        printf("No hay interfaz\n");
        return;
    }
    esp_netif_ip_info_t ip_info;
    esp_netif_get_ip_info(netif, &ip_info);
    printf("IP: " IPSTR "\n", IP2STR(&ip_info.ip));
}
