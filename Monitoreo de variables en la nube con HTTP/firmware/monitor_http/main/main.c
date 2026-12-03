/*
 * main.c - Monitoreo de variables en la nube mediante HTTP (ESP32-C6, ESP-IDF v6.1)
 * ================================================================================
 *
 * QUE HACE
 *   1. Se conecta al Wi-Fi con example_connect() e imprime la IP: es el codigo
 *      base de la practica "ESP32: Conexiones WIFI".
 *   2. Cada CONFIG_MONITOR_PERIODO_S segundos lee tres variables:
 *        field1  temperatura del chip, en C (mediana de 5 lecturas)
 *        field2  intensidad de la senal Wi-Fi (RSSI), en dBm
 *        field3  memoria RAM libre, en KiB
 *   3. Las envia con una peticion HTTP GET al servidor, con la misma API de
 *      ThingSpeak:
 *        GET /update?api_key=<CLAVE>&field1=29.42&field2=-58&field3=265
 *      El servidor responde con el numero de entrada que guardo (1, 2, 3...)
 *      o con 0 si la rechazo (clave incorrecta o envio demasiado seguido).
 *
 * HTTP: UNA CONEXION POR LECTURA
 *   A diferencia de MQTT, que mantiene una conexion TCP abierta, aqui cada
 *   envio abre la conexion, manda la peticion, lee la respuesta y la cierra.
 *   El registro muestra cuanto tarda cada envio (de abrir a cerrar).
 *
 * SERVIDOR
 *   servidor/servidor.py, en un PC de la misma red, hace el papel de la nube.
 *   Para usar ThingSpeak basta cambiar en menuconfig la URL por
 *   http://api.thingspeak.com y la clave por la Write API Key del canal.
 *
 * EN LA PLACA Y EN EL PC
 *   Este archivo es el mismo en los dos casos. plataforma_esp32c6.c lee el
 *   sensor real; plataforma_simulada.c (target linux) genera los valores.
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_err.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "protocol_examples_common.h"   // example_connect(): Wi-Fi de menuconfig

#include "plataforma.h"

static const char *TAG = "MONITOR_HTTP";

// Cada temperatura es la mediana de varias lecturas seguidas: en la practica de
// MQTT el sensor dio una vez un salto de +27,88 C, y la mediana lo descarta.
#define LECTURAS_POR_MUESTRA     5
#define PAUSA_ENTRE_LECTURAS_MS  20
#define LIMITE_ANOMALIA_C        5.0f

#define TAMANO_URL               256
#define TAMANO_RESPUESTA         32      // el servidor solo responde un numero
#define TIEMPO_MAXIMO_MS         5000    // espera maxima por una respuesta

typedef struct {
    float temperatura_c;
    int rssi_dbm;
    uint32_t memoria_libre_kib;
} variables_t;

/* -------------------------------------------------------- Variables ----- */

static int comparar(const void *a, const void *b)
{
    float primera = *(const float *)a, segunda = *(const float *)b;
    return (primera > segunda) - (primera < segunda);
}

// Lee el sensor LECTURAS_POR_MUESTRA veces y devuelve la mediana. Avisa de las
// lecturas que se alejan de ella, que la mediana deja fuera.
static esp_err_t leer_temperatura(float *mediana)
{
    float lecturas[LECTURAS_POR_MUESTRA];
    int validas = 0;
    for (int intento = 0; intento < LECTURAS_POR_MUESTRA; intento++) {
        if (plataforma_leer_temperatura(&lecturas[validas]) == ESP_OK) {
            validas++;
        }
        vTaskDelay(pdMS_TO_TICKS(PAUSA_ENTRE_LECTURAS_MS));
    }
    if (validas < 3) {
        return ESP_FAIL;
    }
    qsort(lecturas, validas, sizeof(float), comparar);
    *mediana = lecturas[validas / 2];
    for (int i = 0; i < validas; i++) {
        if (lecturas[i] - *mediana > LIMITE_ANOMALIA_C || *mediana - lecturas[i] > LIMITE_ANOMALIA_C) {
            ESP_LOGW(TAG, "Lectura anomala descartada: %.2f C (mediana %.2f C)", lecturas[i], *mediana);
        }
    }
    return ESP_OK;
}

static esp_err_t leer_variables(variables_t *v)
{
    esp_err_t resultado = leer_temperatura(&v->temperatura_c);
    if (resultado != ESP_OK) {
        return resultado;
    }
    if (plataforma_leer_rssi(&v->rssi_dbm) != ESP_OK) {
        v->rssi_dbm = 0;                 // sin datos del punto de acceso
    }
    v->memoria_libre_kib = plataforma_memoria_libre_kib();
    return ESP_OK;
}

/* ------------------------------------------------------------- HTTP ----- */

// Envia una lectura con GET /update y devuelve el numero de entrada que asigno
// el servidor (0 = rechazada, -1 = no hubo respuesta). Deja en *codigo el
// estado HTTP y en *duracion_ms lo que tardo de abrir la conexion a cerrarla.
static long enviar(const variables_t *v, int *codigo, int64_t *duracion_ms)
{
    char url[TAMANO_URL];
    snprintf(url, sizeof(url), "%s/update?api_key=%s&field1=%.2f&field2=%d&field3=%" PRIu32,
             CONFIG_MONITOR_URL_SERVIDOR, CONFIG_MONITOR_API_KEY,
             v->temperatura_c, v->rssi_dbm, v->memoria_libre_kib);

    esp_http_client_config_t configuracion = {
        .url = url,
        .method = HTTP_METHOD_GET,
        .timeout_ms = TIEMPO_MAXIMO_MS,
    };
    char respuesta[TAMANO_RESPUESTA + 1] = {0};
    long entrada = -1;
    *codigo = 0;

    int64_t inicio = plataforma_ms();
    esp_http_client_handle_t cliente = esp_http_client_init(&configuracion);
    if (cliente == NULL) {
        ESP_LOGE(TAG, "No se pudo crear el cliente HTTP");
        return -1;
    }
    esp_err_t resultado = esp_http_client_open(cliente, 0);     // 0: GET sin cuerpo
    if (resultado != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo conectar con %s: %s", CONFIG_MONITOR_URL_SERVIDOR,
                 esp_err_to_name(resultado));
    } else if (esp_http_client_fetch_headers(cliente) < 0) {
        ESP_LOGE(TAG, "El servidor no envio las cabeceras de la respuesta");
    } else {
        int leidos = esp_http_client_read_response(cliente, respuesta, TAMANO_RESPUESTA);
        *codigo = esp_http_client_get_status_code(cliente);
        if (leidos >= 0) {
            respuesta[leidos] = '\0';
            entrada = strtol(respuesta, NULL, 10);
        }
    }
    esp_http_client_close(cliente);
    esp_http_client_cleanup(cliente);
    *duracion_ms = plataforma_ms() - inicio;
    return entrada;
}

/* ------------------------------------------------------------ Tarea ----- */

static void tarea_monitor(void *argumentos)
{
    int aceptados = 0, rechazados = 0, fallidos = 0;
    for (int envio = 1; CONFIG_MONITOR_ENVIOS == 0 || envio <= CONFIG_MONITOR_ENVIOS; envio++) {
        int64_t inicio_ciclo = plataforma_ms();
        variables_t v;
        if (leer_variables(&v) != ESP_OK) {
            ESP_LOGE(TAG, "No se pudo leer el sensor de temperatura");
            fallidos++;
        } else {
            int codigo;
            int64_t duracion_ms;
            long entrada = enviar(&v, &codigo, &duracion_ms);
            if (entrada > 0) {
                aceptados++;
                ESP_LOGI(TAG, "Envio %d: T=%.2f C  RSSI=%d dBm  RAM=%" PRIu32 " KiB -> HTTP %d, entrada %ld (%" PRId64 " ms)",
                         envio, v.temperatura_c, v.rssi_dbm, v.memoria_libre_kib, codigo, entrada, duracion_ms);
            } else if (entrada == 0) {
                rechazados++;
                ESP_LOGW(TAG, "Envio %d rechazado: HTTP %d, respuesta 0 (clave incorrecta o envio muy seguido) (%" PRId64 " ms)",
                         envio, codigo, duracion_ms);
            } else {
                fallidos++;
                ESP_LOGE(TAG, "Envio %d sin respuesta (%" PRId64 " ms); se reintenta en el siguiente periodo",
                         envio, duracion_ms);
            }
        }
        // El periodo se cuenta desde el inicio del ciclo, no desde el final,
        // para que leer y enviar no retrasen los envios siguientes.
        int64_t transcurrido = plataforma_ms() - inicio_ciclo;
        int64_t espera = (int64_t)CONFIG_MONITOR_PERIODO_S * 1000 - transcurrido;
        if (espera > 0 && (CONFIG_MONITOR_ENVIOS == 0 || envio < CONFIG_MONITOR_ENVIOS)) {
            vTaskDelay(pdMS_TO_TICKS(espera));
        }
    }
    ESP_LOGI(TAG, "Fin: %d aceptados, %d rechazados, %d sin respuesta", aceptados, rechazados, fallidos);
#if CONFIG_IDF_TARGET_LINUX
    exit(0);                             // en el PC, terminar el programa
#else
    vTaskDelete(NULL);
#endif
}

/* --------------------------------------------------------- app_main ----- */

void app_main(void)
{
    ESP_LOGI(TAG, "Iniciando monitoreo HTTP -> %s cada %d s", CONFIG_MONITOR_URL_SERVIDOR,
             CONFIG_MONITOR_PERIODO_S);
    ESP_ERROR_CHECK(plataforma_iniciar());

    // Base de la practica de Wi-Fi: NVS, red, eventos, example_connect() e IP.
    esp_err_t resultado = nvs_flash_init();
    if (resultado == ESP_ERR_NVS_NO_FREE_PAGES || resultado == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        resultado = nvs_flash_init();
    }
    ESP_ERROR_CHECK(resultado);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(example_connect());
    plataforma_mostrar_ip();

    if (strcmp(CONFIG_MONITOR_API_KEY, "CLAVE_DE_ESCRITURA") == 0) {
        ESP_LOGW(TAG, "La clave es la de ejemplo: cambiela en menuconfig por la que imprime servidor.py");
    }

#if CONFIG_IDF_TARGET_LINUX
    tarea_monitor(NULL);                 // en linux, app_main ya corre en su propio hilo
#else
    xTaskCreate(tarea_monitor, "monitor_http", 6144, NULL, 5, NULL);
#endif
}
