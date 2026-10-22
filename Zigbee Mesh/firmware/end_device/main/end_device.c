/*
 * Zigbee Mesh - End Device sleepy (ZED)
 *
 * Ciclo de trabajo:
 *   1. Despierta (timer o GPIO ext1) y lee el sensor ANTES de iniciar el stack.
 *   2. Arranca Zigbee: la primera vez se une por steering; en los ciclos
 *      siguientes recupera la red guardada en NVS.
 *   3. Envía los reportes de temperatura y humedad al coordinador (0x0000).
 *   4. Espera ~2 s y entra en deep sleep CONFIG_ZED_SLEEP_PERIOD_S segundos.
 * La radio no escucha en reposo (rx_on_when_idle = false): es un RFD sleepy.
 *
 * Basado en el ejemplo deep_sleep_end_device de esp-zigbee-sdk v2
 * (Public Domain / CC0).
 */

#include <inttypes.h>

#include "esp_check.h"
#include "esp_err.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_timer.h"
#include "esp_sleep.h"
#include "sys/time.h"
#include "driver/gpio.h"

#if SOC_RTCIO_INPUT_OUTPUT_SUPPORTED
#include "driver/rtc_io.h"
#endif

#include "th_sensor.h"
#include "alarm_timer.h"

#include "esp_zigbee.h"
#include "ezbee/zha.h"

#include "end_device.h"

static const char *TAG = "END_DEVICE";

/* Sobreviven al deep sleep (memoria RTC) */
static RTC_DATA_ATTR uint32_t       s_wake_count;
static RTC_DATA_ATTR struct timeval s_sleep_time;

static esp_timer_handle_t s_sleep_timer;
static float              s_temp_c;
static float              s_hum_pct;
static bool               s_reading_ok;

static int16_t zb_temperature_to_s16(float temp) { return (int16_t)(temp * 100); }

static uint16_t zb_humidity_to_u16(float hum) { return (uint16_t)(hum * 100); }

static void esp_deep_sleep_start_sleep(void *arg)
{
    ESP_LOGI(TAG, "Entrando en deep sleep por %d s", CONFIG_ZED_SLEEP_PERIOD_S);
    gettimeofday(&s_sleep_time, NULL);
    esp_deep_sleep_start();
}

static esp_err_t esp_deep_sleep_wakeup_config(void)
{
    const esp_timer_create_args_t sleep_timer_args = {
        .callback = &esp_deep_sleep_start_sleep,
        .name     = "deep_sleep_timer",
    };
    ESP_RETURN_ON_ERROR(esp_timer_create(&sleep_timer_args, &s_sleep_timer), TAG, "Failed to create timer");

    struct timeval now;
    gettimeofday(&now, NULL);
    int sleep_time_ms = (int)((now.tv_sec - s_sleep_time.tv_sec) * 1000 + (now.tv_usec - s_sleep_time.tv_usec) / 1000);

    s_wake_count++;
    uint32_t causes = esp_sleep_get_wakeup_causes();
    if (causes & BIT(ESP_SLEEP_WAKEUP_EXT1)) {
        ESP_LOGI(TAG, "Ciclo %" PRIu32 ": despertó por GPIO %d tras %d ms de deep sleep", s_wake_count,
                 CONFIG_GPIO_EXT1_WAKEUP_SOURCE, sleep_time_ms);
    } else if (causes & BIT(ESP_SLEEP_WAKEUP_TIMER)) {
        ESP_LOGI(TAG, "Ciclo %" PRIu32 ": despertó por timer tras %d ms de deep sleep", s_wake_count, sleep_time_ms);
    } else {
        ESP_LOGI(TAG, "Ciclo %" PRIu32 ": arranque normal (encendido o reset)", s_wake_count);
    }

    /* El BOOT (GPIO9) no puede despertar al C6: ext1 solo acepta los LP GPIO 0-7 */
    ESP_RETURN_ON_ERROR(esp_sleep_enable_timer_wakeup((uint64_t)CONFIG_ZED_SLEEP_PERIOD_S * 1000000), TAG,
                        "Failed to enable timer wakeup");
    ESP_RETURN_ON_ERROR(esp_sleep_enable_ext1_wakeup(BIT(CONFIG_GPIO_EXT1_WAKEUP_SOURCE), ESP_EXT1_WAKEUP_ANY_LOW), TAG,
                        "Failed to enable ext1 wakeup");
    ESP_ERROR_CHECK(gpio_wakeup_enable(CONFIG_GPIO_EXT1_WAKEUP_SOURCE, GPIO_INTR_LOW_LEVEL));

#if SOC_RTCIO_INPUT_OUTPUT_SUPPORTED
    rtc_gpio_pulldown_dis(CONFIG_GPIO_EXT1_WAKEUP_SOURCE);
    rtc_gpio_pullup_en(CONFIG_GPIO_EXT1_WAKEUP_SOURCE);
#else
    gpio_pulldown_dis(CONFIG_GPIO_EXT1_WAKEUP_SOURCE);
    gpio_pullup_en(CONFIG_GPIO_EXT1_WAKEUP_SOURCE);
#endif

    return ESP_OK;
}

/* Fija los atributos y envía los dos reportes al coordinador. Se llama desde la tarea Zigbee. */
static ezb_err_t esp_zigbee_report_measurements(float temp_c, float hum_pct)
{
    int16_t  temp_value = zb_temperature_to_s16(temp_c);
    uint16_t hum_value  = zb_humidity_to_u16(hum_pct);

    ezb_zcl_set_attr_value(ESP_ZIGBEE_SENSOR_EP_ID, EZB_ZCL_CLUSTER_ID_TEMPERATURE_MEASUREMENT, EZB_ZCL_CLUSTER_SERVER,
                           EZB_ZCL_ATTR_TEMPERATURE_MEASUREMENT_MEASURED_VALUE_ID, EZB_ZCL_STD_MANUF_CODE,
                           (uint8_t *)&temp_value, false);
    ezb_zcl_set_attr_value(ESP_ZIGBEE_SENSOR_EP_ID, EZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT, EZB_ZCL_CLUSTER_SERVER,
                           EZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_MEASURED_VALUE_ID, EZB_ZCL_STD_MANUF_CODE,
                           (uint8_t *)&hum_value, false);

    /* Sin default response: el padre no tiene que guardar una respuesta para un nodo que se va a dormir */
    ezb_zcl_report_attr_cmd_t report_attr_cmd = {
        .cmd_ctrl =
            {
                .fc.direction          = EZB_ZCL_CMD_DIRECTION_TO_CLI,
                .fc.dis_default_rsp    = 1,
                .dst_addr.addr_mode    = EZB_ADDR_MODE_SHORT,
                .dst_addr.u.short_addr = 0x0000,
                .dst_ep                = CONFIG_ZB_MESH_ZC_ENDPOINT,
                .src_ep                = ESP_ZIGBEE_SENSOR_EP_ID,
                .cluster_id            = EZB_ZCL_CLUSTER_ID_TEMPERATURE_MEASUREMENT,
            },
        .payload =
            {
                .attr_id = EZB_ZCL_ATTR_TEMPERATURE_MEASUREMENT_MEASURED_VALUE_ID,
            },
    };
    ezb_err_t ret = ezb_zcl_report_attr_cmd_req(&report_attr_cmd);
    if (ret == EZB_ERR_NONE) {
        report_attr_cmd.cmd_ctrl.cluster_id = EZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT;
        report_attr_cmd.payload.attr_id     = EZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_MEASURED_VALUE_ID;
        ret                                 = ezb_zcl_report_attr_cmd_req(&report_attr_cmd);
    }
    return ret;
}

static void esp_zed_report_and_sleep(void)
{
    static bool is_done = false;

    ESP_RETURN_ON_FALSE(!is_done, , TAG, "Reports already sent in this cycle");
    is_done = true;

    if (s_reading_ok) {
        ezb_err_t ret = esp_zigbee_report_measurements(s_temp_c, s_hum_pct);
        if (ret == EZB_ERR_NONE) {
            ESP_LOGI(TAG, "Reporte enviado al coordinador: temperatura %.2f C, humedad %.2f %%", s_temp_c, s_hum_pct);
        } else {
            ESP_LOGE(TAG, "No se pudo enviar el reporte (error 0x%04x)", ret);
        }
    } else {
        ESP_LOGW(TAG, "Sin lectura válida del sensor; este ciclo no reporta");
    }
    ESP_ERROR_CHECK(esp_timer_start_once(s_sleep_timer, ESP_ZED_AWAKE_AFTER_TX_MS * 1000));
}

static void esp_zigbee_alarm_bdb_commissioning(alarm_timer_arg_t arg)
{
    esp_zigbee_lock_acquire(portMAX_DELAY);
    (void)ezb_bdb_start_top_level_commissioning(arg);
    esp_zigbee_lock_release();
}

static bool esp_zigbee_app_signal_handler(const ezb_app_signal_t *app_signal)
{
    ezb_app_signal_type_t signal_type = ezb_app_signal_get_type(app_signal);

    switch (signal_type) {
    case EZB_ZDO_SIGNAL_SKIP_STARTUP:
        ESP_LOGI(TAG, "Inicializando el stack Zigbee");
        ezb_bdb_start_top_level_commissioning(EZB_BDB_MODE_INITIALIZATION);
        break;
    case EZB_BDB_SIGNAL_DEVICE_FIRST_START:
    case EZB_BDB_SIGNAL_DEVICE_REBOOT: {
        ezb_bdb_comm_status_t status = *((ezb_bdb_comm_status_t *)ezb_app_signal_get_params(app_signal));
        if (status == EZB_BDB_STATUS_SUCCESS) {
            ESP_LOGI(TAG, "Arranque %s", ezb_bdb_is_factory_new() ? "de fábrica (sin red guardada)" : "con red guardada en NVS");
            if (ezb_bdb_is_factory_new()) {
                ezb_bdb_start_top_level_commissioning(EZB_BDB_MODE_NETWORK_STEERING);
            } else {
                ESP_LOGI(TAG, "De vuelta en la red 0x%04hx con dirección corta 0x%04hx", ezb_nwk_get_panid(),
                         ezb_nwk_get_short_address());
                esp_zed_report_and_sleep();
            }
        } else {
            ESP_LOGW(TAG, "%s falló con estado 0x%02x, reintentando", ezb_app_signal_to_string(signal_type), status);
            alarm_timer_schedule(esp_zigbee_alarm_bdb_commissioning, EZB_BDB_MODE_INITIALIZATION, 1000);
        }
    } break;
    case EZB_BDB_SIGNAL_STEERING: {
        ezb_bdb_comm_status_t status = *((ezb_bdb_comm_status_t *)ezb_app_signal_get_params(app_signal));
        if (status == EZB_BDB_STATUS_SUCCESS) {
            ezb_extpanid_t extended_pan_id;
            ezb_nwk_get_extended_panid(&extended_pan_id);
            ESP_LOGI(TAG, "Unido a la red: PAN ID 0x%04hx (EXT 0x%016llx), canal %d, dirección corta 0x%04hx",
                     ezb_nwk_get_panid(), extended_pan_id.u64, ezb_nwk_get_current_channel(), ezb_nwk_get_short_address());
            esp_zed_report_and_sleep();
        } else {
            ESP_LOGW(TAG, "No se pudo unir a la red (estado 0x%02x), reintentando", status);
            alarm_timer_schedule(esp_zigbee_alarm_bdb_commissioning, EZB_BDB_MODE_NETWORK_STEERING, 1000);
        }
    } break;
    case EZB_ZDO_SIGNAL_PARENT_LOST:
        ESP_LOGW(TAG, "Se perdió el padre (keep-alive fallido durante el ED timeout)");
        break;
    case EZB_ZDO_SIGNAL_LEAVE: {
        const ezb_zdo_signal_leave_params_t *leave_params = ezb_app_signal_get_params(app_signal);
        ESP_LOGI(TAG, "Salió de la red (tipo 0x%02x)", leave_params->leave_type);
    } break;
    default:
        ESP_LOGI(TAG, "Zigbee APP Signal: %s(type: 0x%02x)", ezb_app_signal_to_string(signal_type), signal_type);
        break;
    }
    return true;
}

static void esp_zigbee_zcl_core_action_handler(ezb_zcl_core_action_callback_id_t callback_id, void *message)
{
    switch (callback_id) {
    case EZB_ZCL_CORE_DEFAULT_RSP_CB_ID: {
        ezb_zcl_cmd_default_rsp_message_t *default_rsp = (ezb_zcl_cmd_default_rsp_message_t *)message;
        ESP_LOGI(TAG, "Received ZCL Default Response with status(0x%02x)", default_rsp->in.status_code);
    } break;
    default:
        ESP_LOGW(TAG, "ZCL Core Action: ID(0x%04lx)", callback_id);
        break;
    }
}

esp_err_t esp_zigbee_create_sleepy_sensor_device(void)
{
    ezb_af_device_desc_t                dev_desc               = ezb_af_create_device_desc();
    ezb_zha_temperature_sensor_config_t temperature_sensor_cfg = EZB_ZHA_TEMPERATURE_SENSOR_CONFIG();
    temperature_sensor_cfg.basic_cfg.power_source              = EZB_ZCL_BASIC_POWER_SOURCE_BATTERY;
    temperature_sensor_cfg.temp_meas_cfg.min_measured_value    = zb_temperature_to_s16(ESP_TEMP_SENSOR_MIN_VALUE);
    temperature_sensor_cfg.temp_meas_cfg.max_measured_value    = zb_temperature_to_s16(ESP_TEMP_SENSOR_MAX_VALUE);

    ezb_zcl_rel_humidity_measurement_cluster_server_config_t humidity_cfg = {
        .measured_value     = EZB_ZCL_REL_HUMIDITY_MEASUREMENT_MEASURED_VALUE_DEFAULT_VALUE,
        .min_measured_value = 0,     /* 0 %HR */
        .max_measured_value = 10000, /* 100 %HR */
    };

    ezb_af_ep_desc_t ep_desc = ezb_zha_create_temperature_sensor(ESP_ZIGBEE_SENSOR_EP_ID, &temperature_sensor_cfg);
    ezb_zcl_cluster_desc_t basic_desc = {0};

    basic_desc = ezb_af_endpoint_get_cluster_desc(ep_desc, EZB_ZCL_CLUSTER_ID_BASIC, EZB_ZCL_CLUSTER_SERVER);
    ezb_zcl_basic_cluster_desc_add_attr(basic_desc, EZB_ZCL_ATTR_BASIC_MANUFACTURER_NAME_ID, (void *)ESP_MANUFACTURER_NAME);
    ezb_zcl_basic_cluster_desc_add_attr(basic_desc, EZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID, (void *)ESP_MODEL_IDENTIFIER);
    ESP_ERROR_CHECK(ezb_af_endpoint_add_cluster_desc(
        ep_desc, ezb_zcl_rel_humidity_measurement_create_cluster_desc(&humidity_cfg, EZB_ZCL_CLUSTER_SERVER)));

    ESP_ERROR_CHECK(ezb_af_device_add_endpoint_desc(dev_desc, ep_desc));
    ESP_ERROR_CHECK(ezb_af_device_desc_register(dev_desc));

    ezb_zcl_core_action_handler_register(esp_zigbee_zcl_core_action_handler);

    return ESP_OK;
}

esp_err_t esp_zigbee_setup_commissioning(void)
{
    ezb_aps_secur_enable_distributed_security(false);
    ESP_ERROR_CHECK(ezb_bdb_set_primary_channel_set(ESP_ZIGBEE_PRIMARY_CHANNEL_MASK));
    ESP_ERROR_CHECK(ezb_bdb_set_secondary_channel_set(ESP_ZIGBEE_SECONDARY_CHANNEL_MASK));
    ESP_ERROR_CHECK(ezb_app_signal_add_handler(esp_zigbee_app_signal_handler));
    ezb_nwk_set_rx_on_when_idle(false);

    return ESP_OK;
}

static void esp_zigbee_stack_main_task(void *pvParameters)
{
    esp_zigbee_config_t config = ESP_ZIGBEE_DEFAULT_CONFIG();

    ESP_ERROR_CHECK(esp_zigbee_init(&config));

    ESP_ERROR_CHECK(esp_zigbee_setup_commissioning());

    ESP_ERROR_CHECK(esp_zigbee_create_sleepy_sensor_device());

    ESP_ERROR_CHECK(esp_zigbee_start(false));

    esp_zigbee_launch_mainloop();

    esp_zigbee_deinit();

    vTaskDelete(NULL);
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_deep_sleep_wakeup_config());

    /* Se lee antes de arrancar el stack: así la medición no compite con la radio */
    s_reading_ok = th_sensor_init() == ESP_OK && th_sensor_read(&s_temp_c, &s_hum_pct) == ESP_OK;
    if (s_reading_ok) {
        ESP_LOGI(TAG, "Lectura: temperatura %.2f C, humedad %.2f %%", s_temp_c, s_hum_pct);
    } else {
        ESP_LOGW(TAG, "No se pudo leer el sensor en este ciclo");
    }

    ESP_LOGI(TAG, "Iniciando el end device Zigbee (deep sleep de %d s)", CONFIG_ZED_SLEEP_PERIOD_S);
    xTaskCreate(esp_zigbee_stack_main_task, "Zigbee_main", 4096, NULL, 5, NULL);
}
