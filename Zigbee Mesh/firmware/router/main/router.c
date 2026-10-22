/*
 * Zigbee Mesh - Router (ZR)
 *
 * Se une a la red por network steering, lee el sensor cada
 * CONFIG_ROUTER_REPORT_INTERVAL_S segundos y reporta temperatura y humedad
 * directamente al coordinador (0x0000), sin binding. Mantiene la radio
 * encendida y acepta hijos (max_children), así que también enruta el
 * tráfico de otros nodos de la malla.
 * Botón BOOT: reporta de inmediato y abre la red 180 s.
 *
 * Basado en el ejemplo HA_temperature_sensor de esp-zigbee-sdk v2
 * (Public Domain / CC0).
 */

#include "esp_check.h"
#include "esp_err.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "th_sensor.h"
#include "switch_driver.h"
#include "alarm_timer.h"

#include "esp_zigbee.h"
#include "ezbee/zha.h"

#include "router.h"

static const char *TAG = "ROUTER";

static TaskHandle_t s_report_task = NULL;

static int16_t zb_temperature_to_s16(float temp) { return (int16_t)(temp * 100); }

static uint16_t zb_humidity_to_u16(float hum) { return (uint16_t)(hum * 100); }

/* Actualiza los atributos y envía los dos reportes al coordinador. Llamar con el lock tomado. */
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

    /* Reporte explícito: destino fijo = coordinador (0x0000), sin binding ni configure-reporting */
    ezb_zcl_report_attr_cmd_t report_attr_cmd = {
        .cmd_ctrl =
            {
                .fc.direction          = EZB_ZCL_CMD_DIRECTION_TO_CLI,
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

static void esp_app_read_and_report(void)
{
    float temp_c = 0, hum_pct = 0;

    if (th_sensor_read(&temp_c, &hum_pct) != ESP_OK) {
        ESP_LOGW(TAG, "Lectura del sensor fallida; se omite este reporte");
        return;
    }
    esp_zigbee_lock_acquire(portMAX_DELAY);
    ezb_err_t ret = esp_zigbee_report_measurements(temp_c, hum_pct);
    esp_zigbee_lock_release();
    if (ret == EZB_ERR_NONE) {
        ESP_LOGI(TAG, "Reporte enviado al coordinador: temperatura %.2f C, humedad %.2f %%", temp_c, hum_pct);
    } else {
        ESP_LOGE(TAG, "No se pudo enviar el reporte (error 0x%04x)", ret);
    }
}

/* Única tarea que lee el sensor: así el botón nunca lee el DHT al mismo tiempo que el periodo. */
static void esp_app_report_task(void *arg)
{
    for (;;) {
        esp_app_read_and_report();
        /* Espera el periodo, o menos si el botón BOOT la notifica */
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(CONFIG_ROUTER_REPORT_INTERVAL_S * 1000));
    }
}

static void esp_app_start_reporting(void)
{
    if (s_report_task == NULL) {
        xTaskCreate(esp_app_report_task, "report", 4096, NULL, 4, &s_report_task);
    }
}

static void button_event_handler(switch_driver_handle_t handle)
{
    ESP_RETURN_ON_FALSE(handle != SWITCH_INV_HANDLE, , TAG, "Invalid switch handle");

    if (s_report_task) {
        xTaskNotifyGive(s_report_task);
    }
    esp_zigbee_lock_acquire(portMAX_DELAY);
    ezb_err_t ret = ezb_bdb_open_network(ESP_ZIGBEE_PERMIT_JOIN_SEC);
    esp_zigbee_lock_release();
    if (ret != EZB_ERR_NONE) {
        ESP_LOGE(TAG, "No se pudo abrir la red (error 0x%04x)", ret);
    }
}

static esp_err_t deferred_driver_init(void)
{
    static bool is_inited = false;

    ESP_RETURN_ON_FALSE(!is_inited, ESP_OK, TAG, "Deferred driver already initialized");

    switch_driver_config_t config = {
        .gpio_num = CONFIG_GPIO_BOOT_ON_DEVKIT,
        .event_cb = button_event_handler,
    };
    switch_driver_handle_t handle = switch_driver_init(&config);
    is_inited                     = handle == SWITCH_INV_HANDLE ? false : true;

    return is_inited ? ESP_OK : ESP_FAIL;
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
            ESP_LOGI(TAG, "Inicialización diferida de drivers: %s", deferred_driver_init() ? "falló" : "correcta");
            ESP_LOGI(TAG, "Arranque %s", ezb_bdb_is_factory_new() ? "de fábrica (sin red guardada)" : "con red guardada en NVS");
            if (ezb_bdb_is_factory_new()) {
                ezb_bdb_start_top_level_commissioning(EZB_BDB_MODE_NETWORK_STEERING);
            } else {
                ESP_LOGI(TAG, "De vuelta en la red 0x%04hx con dirección corta 0x%04hx", ezb_nwk_get_panid(),
                         ezb_nwk_get_short_address());
                esp_app_start_reporting();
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
            esp_app_start_reporting();
        } else {
            ESP_LOGW(TAG, "No se pudo unir a la red (estado 0x%02x), reintentando", status);
            alarm_timer_schedule(esp_zigbee_alarm_bdb_commissioning, EZB_BDB_MODE_NETWORK_STEERING, 1000);
        }
    } break;
    case EZB_ZDO_SIGNAL_DEVICE_ANNCE: {
        const ezb_zdo_signal_device_annce_params_t *dev_annce_params = ezb_app_signal_get_params(app_signal);
        ESP_LOGI(TAG, "Nuevo nodo en la red o re-unión (short: 0x%04hx)", dev_annce_params->short_addr);
    } break;
    case EZB_ZDO_SIGNAL_LEAVE: {
        const ezb_zdo_signal_leave_params_t *leave_params = ezb_app_signal_get_params(app_signal);
        ESP_LOGI(TAG, "Salió de la red (tipo 0x%02x)", leave_params->leave_type);
    } break;
    case EZB_NWK_SIGNAL_PERMIT_JOIN_STATUS: {
        uint8_t duration = *(uint8_t *)ezb_app_signal_get_params(app_signal);
        if (duration) {
            ESP_LOGI(TAG, "Red 0x%04hx abierta durante %d s", ezb_nwk_get_panid(), duration);
        } else {
            ESP_LOGW(TAG, "Red 0x%04hx cerrada: no se aceptan nuevos nodos", ezb_nwk_get_panid());
        }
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
        ESP_LOGI(TAG, "Received ZCL Default Response: status(0x%02x)", default_rsp->in.status_code);
    } break;
    default:
        ESP_LOGW(TAG, "ZCL Core Action: ID(0x%04lx)", callback_id);
        break;
    }
}

esp_err_t esp_zigbee_create_router_sensor_device(void)
{
    ezb_af_device_desc_t                dev_desc               = ezb_af_create_device_desc();
    ezb_zha_temperature_sensor_config_t temperature_sensor_cfg = EZB_ZHA_TEMPERATURE_SENSOR_CONFIG();
    temperature_sensor_cfg.basic_cfg.power_source              = EZB_ZCL_BASIC_POWER_SOURCE_DC_SOURCE; /* USB */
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

    return ESP_OK;
}

static void esp_zigbee_stack_main_task(void *pvParameters)
{
    esp_zigbee_config_t config = ESP_ZIGBEE_DEFAULT_CONFIG();

    ESP_ERROR_CHECK(esp_zigbee_init(&config));

    ESP_ERROR_CHECK(esp_zigbee_setup_commissioning());

    ESP_ERROR_CHECK(esp_zigbee_create_router_sensor_device());

    ESP_ERROR_CHECK(esp_zigbee_start(false));

    esp_zigbee_launch_mainloop();

    esp_zigbee_deinit();

    vTaskDelete(NULL);
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(th_sensor_init());
    ESP_LOGI(TAG, "Iniciando el router Zigbee (reporte cada %d s)", CONFIG_ROUTER_REPORT_INTERVAL_S);
    xTaskCreate(esp_zigbee_stack_main_task, "Zigbee_main", 4096, NULL, 5, NULL);
}
