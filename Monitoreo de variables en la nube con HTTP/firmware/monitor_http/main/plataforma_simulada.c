/*
 * plataforma_simulada.c - Las mismas variables, generadas en el PC.
 *
 * Se compila solo con el target linux de ESP-IDF. Todo lo demas (FreeRTOS,
 * esp_http_client, el registro ESP_LOG) es el codigo real de ESP-IDF, que en
 * linux usa los sockets del PC en lugar del Wi-Fi.
 *
 * Los valores imitan lo que midio la placa en la practica de MQTT:
 *   Temperatura  29 C +- 1,5 C (una onda de 5 min) + ruido de 0,3 C. Una de
 *                cada 40 lecturas sale con +27,88 C, el salto del sensor que
 *                aparecio en la placa; la mediana de main.c debe descartarlo.
 *   RSSI         -58 dBm +- 4 dBm
 *   Memoria      ~265 KiB libres, con +-3 KiB de variacion
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "plataforma.h"

#define PI                       3.14159265f
#define TEMPERATURA_MEDIA_C      29.0f
#define AMPLITUD_C               1.5f
#define PERIODO_ONDA_S           300.0f
#define RUIDO_C                  0.3f
#define SALTO_ANOMALO_C          27.88f   // el escalon que se vio en la placa
#define UNA_ANOMALIA_CADA        40

static int64_t inicio_ms;
static unsigned lecturas_hechas;

// Numero al azar entre -1 y 1.
static float azar(void)
{
    return 2.0f * (float)rand() / (float)RAND_MAX - 1.0f;
}

esp_err_t plataforma_iniciar(void)
{
    srand((unsigned)time(NULL));
    inicio_ms = plataforma_ms();
    return ESP_OK;
}

esp_err_t plataforma_leer_temperatura(float *celsius)
{
    float segundos = (float)(plataforma_ms() - inicio_ms) / 1000.0f;
    float valor = TEMPERATURA_MEDIA_C + AMPLITUD_C * sinf(2.0f * PI * segundos / PERIODO_ONDA_S)
                  + RUIDO_C * azar();
    if (++lecturas_hechas % UNA_ANOMALIA_CADA == 0) {
        valor += SALTO_ANOMALO_C;
    }
    *celsius = valor;
    return ESP_OK;
}

esp_err_t plataforma_leer_rssi(int *dbm)
{
    *dbm = -58 + (int)lroundf(4.0f * azar());
    return ESP_OK;
}

uint32_t plataforma_memoria_libre_kib(void)
{
    return 265 + (uint32_t)lroundf(3.0f * azar());
}

int64_t plataforma_ms(void)
{
    struct timespec ahora;
    clock_gettime(CLOCK_MONOTONIC, &ahora);
    return (int64_t)ahora.tv_sec * 1000 + ahora.tv_nsec / 1000000;
}

void plataforma_mostrar_ip(void)
{
    printf("IP: la del PC (simulacion: sin Wi-Fi, se usan los sockets del sistema)\n");
}
