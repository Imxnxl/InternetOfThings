/*
 * th_sensor: lectura de temperatura y humedad para la práctica Zigbee Mesh.
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>

#include "esp_check.h"
#include "esp_err.h"
#include "esp_log.h"
#include "sdkconfig.h"

#include "th_sensor.h"

static const char *TAG = "TH_SENSOR";

#if CONFIG_TH_SENSOR_INTERNAL_SIM

#include "driver/temperature_sensor.h"
#include "esp_random.h"

static temperature_sensor_handle_t s_tsens = NULL;

esp_err_t th_sensor_init(void)
{
    temperature_sensor_config_t config = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    ESP_RETURN_ON_ERROR(temperature_sensor_install(&config, &s_tsens), TAG, "No se pudo instalar el sensor interno");
    ESP_RETURN_ON_ERROR(temperature_sensor_enable(s_tsens), TAG, "No se pudo habilitar el sensor interno");
    ESP_LOGW(TAG, "Modo sin sensor externo: temperatura interna del chip y humedad SIMULADA");
    return ESP_OK;
}

esp_err_t th_sensor_read(float *temp_c, float *hum_pct)
{
    ESP_RETURN_ON_ERROR(temperature_sensor_get_celsius(s_tsens, temp_c), TAG, "No se pudo leer el sensor interno");
    *hum_pct = 40.0f + (esp_random() % 1001) / 100.0f; /* humedad simulada: 40.00 a 50.00 %HR */
    return ESP_OK;
}

#else /* DHT11 / DHT22 */

#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define DHT_GPIO CONFIG_TH_SENSOR_DHT_GPIO
#if CONFIG_TH_SENSOR_DHT22
#define DHT_IS_DHT22         true
#define DHT_START_LOW_US     1100 /* DHT22: bajo de 1 a 20 ms */
#define DHT_MIN_INTERVAL_MS  2100 /* DHT22: una lectura cada 2 s como máximo */
#else
#define DHT_IS_DHT22         false
#define DHT_START_LOW_US     20000 /* DHT11: bajo de al menos 18 ms */
#define DHT_MIN_INTERVAL_MS  1100
#endif
#define DHT_RETRIES          3
#define DHT_BIT1_MIN_US      50 /* alto de ~27 us = bit 0, ~70 us = bit 1 */

/* Decodifica la trama de 5 bytes (función pura, se autoverifica en th_sensor_init). */
static esp_err_t dht_decode(const uint8_t d[5], bool dht22, float *temp_c, float *hum_pct)
{
    if ((uint8_t)(d[0] + d[1] + d[2] + d[3]) != d[4]) {
        return ESP_ERR_INVALID_CRC;
    }
    if (dht22) {
        int16_t raw_temp = ((d[2] & 0x7F) << 8) | d[3];
        *hum_pct         = ((d[0] << 8) | d[1]) / 10.0f;
        *temp_c          = ((d[2] & 0x80) ? -raw_temp : raw_temp) / 10.0f;
    } else {
        *hum_pct = d[0] + d[1] / 10.0f;
        *temp_c  = d[2] + d[3] / 10.0f; /* el DHT11 solo mide de 0 a 50 °C */
    }
    return ESP_OK;
}

static void dht_decode_selftest(void)
{
    float t = 0, h = 0;
    assert(dht_decode((const uint8_t[]){0x02, 0x8C, 0x01, 0x5F, 0xEE}, true, &t, &h) == ESP_OK && h == 65.2f && t == 35.1f);
    assert(dht_decode((const uint8_t[]){0x02, 0x8C, 0x80, 0x65, 0x73}, true, &t, &h) == ESP_OK && t == -10.1f);
    assert(dht_decode((const uint8_t[]){45, 0, 24, 5, 74}, false, &t, &h) == ESP_OK && h == 45.0f && t == 24.5f);
    assert(dht_decode((const uint8_t[]){0x02, 0x8C, 0x01, 0x5F, 0xEF}, true, &t, &h) == ESP_ERR_INVALID_CRC);
}

/* Espera mientras la línea siga en `level`; devuelve la duración en us o -1 si pasa el timeout. */
static int dht_wait_while(int level, int timeout_us)
{
    int64_t start = esp_timer_get_time();
    while (gpio_get_level(DHT_GPIO) == level) {
        if (esp_timer_get_time() - start > timeout_us) {
            return -1;
        }
    }
    return (int)(esp_timer_get_time() - start);
}

/* No deshabilita interrupciones (la radio 802.15.4 las necesita): si una interrupción
 * deforma un pulso, falla el checksum o el timeout y th_sensor_read reintenta. */
static esp_err_t dht_read_raw(uint8_t d[5])
{
    gpio_set_level(DHT_GPIO, 0);
    esp_rom_delay_us(DHT_START_LOW_US);
    gpio_set_level(DHT_GPIO, 1); /* libera la línea (open-drain con pull-up) */

    /* Respuesta del sensor: bajo ~80 us y alto ~80 us */
    if (dht_wait_while(1, 100) < 0 || dht_wait_while(0, 120) < 0 || dht_wait_while(1, 120) < 0) {
        return ESP_ERR_TIMEOUT;
    }
    for (int i = 0; i < 40; i++) {
        if (dht_wait_while(0, 100) < 0) {
            return ESP_ERR_TIMEOUT;
        }
        int high_us = dht_wait_while(1, 120);
        if (high_us < 0) {
            return ESP_ERR_TIMEOUT;
        }
        d[i / 8] = (d[i / 8] << 1) | (high_us > DHT_BIT1_MIN_US);
    }
    return ESP_OK;
}

esp_err_t th_sensor_init(void)
{
    dht_decode_selftest();

    gpio_config_t io_conf = {
        .pin_bit_mask = 1ULL << DHT_GPIO,
        .mode         = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&io_conf), TAG, "No se pudo configurar el GPIO del DHT");
    gpio_set_level(DHT_GPIO, 1);
    ESP_LOGI(TAG, "Sensor %s en GPIO %d", DHT_IS_DHT22 ? "DHT22" : "DHT11", DHT_GPIO);
    return ESP_OK;
}

esp_err_t th_sensor_read(float *temp_c, float *hum_pct)
{
    esp_err_t ret = ESP_FAIL;
    for (int attempt = 1; attempt <= DHT_RETRIES; attempt++) {
        uint8_t data[5] = {0};
        ret = dht_read_raw(data);
        if (ret == ESP_OK) {
            ret = dht_decode(data, DHT_IS_DHT22, temp_c, hum_pct);
        }
        if (ret == ESP_OK) {
            return ESP_OK;
        }
        ESP_LOGW(TAG, "Lectura del DHT fallida (%s), intento %d/%d", esp_err_to_name(ret), attempt, DHT_RETRIES);
        vTaskDelay(pdMS_TO_TICKS(DHT_MIN_INTERVAL_MS));
    }
    return ret;
}

#endif
