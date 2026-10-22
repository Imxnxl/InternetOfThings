/*
 * Zigbee Mesh - Coordinador (ZC)
 *
 * Forma la red, la abre 180 s para que se unan el router y el end device,
 * recibe sus reportes de temperatura (0x0402) y humedad (0x0405) y los
 * imprime también como línea JSON (DATA {...}) para guardarlos en CSV.
 * El botón BOOT reabre la red e imprime la tabla de vecinos y de nodos.
 *
 * Basado en el ejemplo HA_thermostat de esp-zigbee-sdk v2
 * (Public Domain / CC0).
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_check.h"
#include "esp_err.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "switch_driver.h"
#include "alarm_timer.h"

#include "esp_zigbee.h"
#include "ezbee/zha.h"

#include "coordinator.h"

static const char *TAG = "COORDINATOR";

/* Bits de "capability" del Device Announce (MAC capability flags) */
#define MAC_CAP_DEVICE_TYPE_FFD (1U << 1) /* 1 = FFD (router), 0 = RFD (end device) */
#define MAC_CAP_MAINS_POWERED   (1U << 2)
#define MAC_CAP_RX_ON_WHEN_IDLE (1U << 3)

#define NODE_FRESH_TEMP (1U << 0)
#define NODE_FRESH_HUM  (1U << 1)

/* Nodo conocido por el coordinador. Solo se toca desde la tarea Zigbee o con el lock tomado. */
typedef struct {
    ezb_shortaddr_t short_addr;
    ezb_extaddr_t   ieee_addr;
    uint8_t         capability;
    bool            announced; /* true si ya llegó su Device Announce */
    uint8_t         fresh;     /* lecturas recibidas desde la última línea DATA */
    float           temp;
    float           hum;
} zc_node_t;

static zc_node_t s_nodes[ESP_ZIGBEE_MAX_NODES];
static int       s_node_count = 0;

static const char *zc_device_type_to_string(uint8_t device_type)
{
    switch (device_type) {
    case EZB_NWK_DEVICE_TYPE_COORDINATOR:
        return "ZC";
    case EZB_NWK_DEVICE_TYPE_ROUTER:
        return "ZR";
    case EZB_NWK_DEVICE_TYPE_END_DEVICE:
        return "ZED";
    default:
        return "?";
    }
}

static const char *zc_relationship_to_string(uint8_t relationship)
{
    switch (relationship) {
    case EZB_NWK_RELATIONSHIP_PARENT:
        return "padre";
    case EZB_NWK_RELATIONSHIP_CHILD:
        return "hijo";
    case EZB_NWK_RELATIONSHIP_SIBLING:
        return "hermano";
    default:
        return "otro";
    }
}

static zc_node_t *zc_node_get(ezb_shortaddr_t short_addr, bool create)
{
    for (int i = 0; i < s_node_count; i++) {
        if (s_nodes[i].short_addr == short_addr) {
            return &s_nodes[i];
        }
    }
    if (!create || s_node_count >= ESP_ZIGBEE_MAX_NODES) {
        return NULL;
    }
    zc_node_t *node = &s_nodes[s_node_count++];
    memset(node, 0, sizeof(*node));
    node->short_addr = short_addr;
    node->temp       = NAN;
    node->hum        = NAN;
    return node;
}

/* Un nodo que se vuelve a unir puede traer otra dirección corta: se busca primero por IEEE. */
static zc_node_t *zc_node_get_by_annce(const ezb_zdo_signal_device_annce_params_t *annce)
{
    for (int i = 0; i < s_node_count; i++) {
        if (ezb_eui64_compare(&s_nodes[i].ieee_addr, &annce->device_addr)) {
            s_nodes[i].short_addr = annce->short_addr;
            return &s_nodes[i];
        }
    }
    return zc_node_get(annce->short_addr, true);
}

static const char *zc_node_role(const zc_node_t *node, ezb_shortaddr_t short_addr)
{
    if (node && node->announced) {
        return (node->capability & MAC_CAP_DEVICE_TYPE_FFD) ? "ZR" : "ZED";
    }
    /* Sin Device Announce (p. ej. el ZC se reinició): se consulta la tabla de vecinos */
    ezb_nwk_info_iterator_t iterator = EZB_NWK_INFO_ITERATOR_INIT;
    ezb_nwk_neighbor_info_t nbr_info;
    while (ezb_nwk_get_next_neighbor(&iterator, &nbr_info) == EZB_ERR_NONE) {
        if (nbr_info.short_addr == short_addr) {
            return zc_device_type_to_string(nbr_info.device_type);
        }
    }
    return "?";
}

static void zc_print_tables(void)
{
    ezb_nwk_info_iterator_t iterator = EZB_NWK_INFO_ITERATOR_INIT;
    ezb_nwk_neighbor_info_t nbr_info;

    ESP_LOGI(TAG, "Tabla de vecinos (short | IEEE | tipo | relación | profundidad | LQI | RSSI):");
    while (ezb_nwk_get_next_neighbor(&iterator, &nbr_info) == EZB_ERR_NONE) {
        ESP_LOGI(TAG, "  0x%04hx | %016llx | %-3s | %-7s | %d | %3d | %4d dBm", nbr_info.short_addr,
                 (unsigned long long)nbr_info.ieee_addr.u64, zc_device_type_to_string(nbr_info.device_type),
                 zc_relationship_to_string(nbr_info.relationship), nbr_info.depth, nbr_info.lqi, nbr_info.rssi);
    }
    ESP_LOGI(TAG, "Nodos conocidos (%d) (short | IEEE | rol | última temp | última hum):", s_node_count);
    for (int i = 0; i < s_node_count; i++) {
        const zc_node_t *node = &s_nodes[i];
        ESP_LOGI(TAG, "  0x%04hx | %016llx | %-3s | %.2f C | %.2f %%", node->short_addr,
                 (unsigned long long)node->ieee_addr.u64, zc_node_role(node, node->short_addr), node->temp, node->hum);
    }
}

static void button_event_handler(switch_driver_handle_t handle)
{
    ESP_RETURN_ON_FALSE(handle != SWITCH_INV_HANDLE, , TAG, "Invalid switch handle");

    esp_zigbee_lock_acquire(portMAX_DELAY);
    ezb_err_t ret = ezb_bdb_open_network(ESP_ZIGBEE_PERMIT_JOIN_SEC);
    zc_print_tables();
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
                ezb_bdb_start_top_level_commissioning(EZB_BDB_MODE_NETWORK_FORMATION);
            } else {
                ezb_bdb_open_network(ESP_ZIGBEE_PERMIT_JOIN_SEC);
            }
        } else {
            ESP_LOGW(TAG, "%s falló con estado 0x%02x, reintentando", ezb_app_signal_to_string(signal_type), status);
            alarm_timer_schedule(esp_zigbee_alarm_bdb_commissioning, EZB_BDB_MODE_INITIALIZATION, 1000);
        }
    } break;
    case EZB_BDB_SIGNAL_FORMATION: {
        ezb_bdb_comm_status_t status = *((ezb_bdb_comm_status_t *)ezb_app_signal_get_params(app_signal));
        if (status == EZB_BDB_STATUS_SUCCESS) {
            ezb_extpanid_t extended_pan_id;
            ezb_nwk_get_extended_panid(&extended_pan_id);
            ESP_LOGI(TAG, "Red formada: PAN ID 0x%04hx (EXT 0x%016llx), canal %d, dirección corta 0x%04hx",
                     ezb_nwk_get_panid(), extended_pan_id.u64, ezb_nwk_get_current_channel(), ezb_nwk_get_short_address());
            ezb_bdb_start_top_level_commissioning(EZB_BDB_MODE_NETWORK_STEERING);
        } else {
            ESP_LOGW(TAG, "No se pudo formar la red (estado 0x%02x), reintentando", status);
            alarm_timer_schedule(esp_zigbee_alarm_bdb_commissioning, EZB_BDB_MODE_NETWORK_FORMATION, 1000);
        }
    } break;
    case EZB_BDB_SIGNAL_STEERING: {
        ezb_bdb_comm_status_t status = *((ezb_bdb_comm_status_t *)ezb_app_signal_get_params(app_signal));
        if (status == EZB_BDB_STATUS_SUCCESS) {
            ESP_LOGI(TAG, "Network steering completado");
        } else {
            ESP_LOGW(TAG, "Network steering falló (estado 0x%02x), reintentando", status);
            alarm_timer_schedule(esp_zigbee_alarm_bdb_commissioning, EZB_BDB_MODE_NETWORK_STEERING, 1000);
        }
    } break;
    case EZB_ZDO_SIGNAL_DEVICE_ANNCE: {
        const ezb_zdo_signal_device_annce_params_t *annce = ezb_app_signal_get_params(app_signal);
        zc_node_t                                  *node  = zc_node_get_by_annce(annce);
        if (node) {
            node->ieee_addr  = annce->device_addr;
            node->capability = annce->capability;
            node->announced  = true;
        }
        ESP_LOGI(TAG, "Device Announce: short 0x%04hx, IEEE %016llx, capability 0x%02x -> %s, %s, rx_on_when_idle=%d",
                 annce->short_addr, (unsigned long long)annce->device_addr.u64, annce->capability,
                 (annce->capability & MAC_CAP_DEVICE_TYPE_FFD) ? "FFD (router)" : "RFD (end device)",
                 (annce->capability & MAC_CAP_MAINS_POWERED) ? "alimentado por red" : "batería",
                 (annce->capability & MAC_CAP_RX_ON_WHEN_IDLE) ? 1 : 0);
    } break;
    case EZB_ZDO_SIGNAL_DEVICE_UPDATE: {
        const ezb_zdo_signal_device_update_params_t *update = ezb_app_signal_get_params(app_signal);
        ESP_LOGI(TAG, "Device Update: short 0x%04hx, IEEE %016llx, estado 0x%02x, padre 0x%04hx", update->short_addr,
                 (unsigned long long)update->device_addr.u64, update->status, update->parent_short);
    } break;
    case EZB_ZDO_SIGNAL_LEAVE_INDICATION: {
        const ezb_zdo_signal_leave_indication_params_t *leave_ind_params = ezb_app_signal_get_params(app_signal);
        ESP_LOGI(TAG, "El nodo 0x%04hx salió de la red", leave_ind_params->short_addr);
    } break;
    case EZB_NWK_SIGNAL_PERMIT_JOIN_STATUS: {
        uint8_t duration = *(uint8_t *)ezb_app_signal_get_params(app_signal);
        if (duration) {
            ESP_LOGI(TAG, "Red 0x%04hx abierta durante %d s", ezb_nwk_get_panid(), duration);
        } else {
            ESP_LOGW(TAG, "Red 0x%04hx cerrada: no se aceptan nuevos nodos (BOOT para reabrir)", ezb_nwk_get_panid());
        }
    } break;
    default:
        ESP_LOGI(TAG, "Zigbee APP Signal: %s(type: 0x%02x)", ezb_app_signal_to_string(signal_type), signal_type);
        break;
    }
    return true;
}

static float zb_s16_to_temperature(int16_t value) { return 1.0f * value / 100; }

static float zb_u16_to_humidity(uint16_t value) { return 1.0f * value / 100; }

static void zcl_core_cmd_report_attr_handler(ezb_zcl_cmd_report_attr_message_t *message)
{
    ESP_RETURN_ON_FALSE(message && message->in.header, , TAG, "message is empty");

    const ezb_zcl_cmd_hdr_t *header     = message->in.header;
    ezb_shortaddr_t          src_addr   = header->src_addr.u.short_addr;
    uint16_t                 cluster_id = message->info.cluster_id;
    zc_node_t               *node       = zc_node_get(src_addr, true);

    for (ezb_zcl_report_attr_variable_t *var = message->in.variables; var; var = var->next) {
        if (cluster_id == EZB_ZCL_CLUSTER_ID_TEMPERATURE_MEASUREMENT &&
            var->attr_id == EZB_ZCL_ATTR_TEMPERATURE_MEASUREMENT_MEASURED_VALUE_ID) {
            float temp = zb_s16_to_temperature(*(int16_t *)var->attr_value);
            ESP_LOGI(TAG, "Reporte de 0x%04hx (ep %d, RSSI %d dBm): temperatura %.2f C", src_addr, header->src_ep,
                     header->rssi, temp);
            if (node) {
                node->temp = temp;
                node->fresh |= NODE_FRESH_TEMP;
            }
        } else if (cluster_id == EZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT &&
                   var->attr_id == EZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_MEASURED_VALUE_ID) {
            float hum = zb_u16_to_humidity(*(uint16_t *)var->attr_value);
            ESP_LOGI(TAG, "Reporte de 0x%04hx (ep %d, RSSI %d dBm): humedad %.2f %%", src_addr, header->src_ep,
                     header->rssi, hum);
            if (node) {
                node->hum = hum;
                node->fresh |= NODE_FRESH_HUM;
            }
        } else {
            ESP_LOGW(TAG, "Reporte no esperado: cluster 0x%04x, atributo 0x%04x", cluster_id, var->attr_id);
        }
    }

    /* Una línea DATA por ciclo, cuando ya llegaron la temperatura y la humedad nuevas */
    if (node && node->fresh == (NODE_FRESH_TEMP | NODE_FRESH_HUM)) {
        printf("DATA {\"src\":\"0x%04hx\",\"role\":\"%s\",\"temp\":%.2f,\"hum\":%.2f,\"rssi\":%d}\n", src_addr,
               zc_node_role(node, src_addr), node->temp, node->hum, header->rssi);
        node->fresh = 0;
    }
}

static void esp_zigbee_zcl_core_action_handler(ezb_zcl_core_action_callback_id_t callback_id, void *message)
{
    switch (callback_id) {
    case EZB_ZCL_CORE_REPORT_ATTR_CB_ID:
        zcl_core_cmd_report_attr_handler(message);
        break;
    case EZB_ZCL_CORE_DEFAULT_RSP_CB_ID: {
        ezb_zcl_cmd_default_rsp_message_t *default_rsp = (ezb_zcl_cmd_default_rsp_message_t *)message;
        ESP_LOGI(TAG, "Received ZCL Default Response: 0x%02x", default_rsp->in.status_code);
    } break;
    default:
        ESP_LOGW(TAG, "ZCL Core Action: ID(0x%04lx)", callback_id);
        break;
    }
}

esp_err_t esp_zigbee_create_coordinator_device(void)
{
    ezb_af_device_desc_t dev_desc  = ezb_af_create_device_desc();
    ezb_af_ep_config_t   ep_config = {
          .ep_id              = ESP_ZIGBEE_COORDINATOR_EP_ID,
          .app_profile_id     = EZB_AF_HA_PROFILE_ID,
          .app_device_id      = EZB_ZHA_HOME_GATEWAY_DEVICE_ID,
          .app_device_version = 0,
    };
    ezb_af_ep_desc_t ep_desc = ezb_af_create_endpoint_desc(&ep_config);

    ezb_zcl_basic_cluster_server_config_t basic_cfg = {
        .zcl_version  = EZB_ZCL_BASIC_ZCL_VERSION_DEFAULT_VALUE,
        .power_source = EZB_ZCL_BASIC_POWER_SOURCE_DC_SOURCE,
    };
    ezb_zcl_identify_cluster_server_config_t identify_cfg = {
        .identify_time = EZB_ZCL_IDENTIFY_IDENTIFY_TIME_DEFAULT_VALUE,
    };
    ezb_zcl_cluster_desc_t basic_desc = ezb_zcl_basic_create_cluster_desc(&basic_cfg, EZB_ZCL_CLUSTER_SERVER);
    ezb_zcl_basic_cluster_desc_add_attr(basic_desc, EZB_ZCL_ATTR_BASIC_MANUFACTURER_NAME_ID, (void *)ESP_MANUFACTURER_NAME);
    ezb_zcl_basic_cluster_desc_add_attr(basic_desc, EZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID, (void *)ESP_MODEL_IDENTIFIER);
    ESP_ERROR_CHECK(ezb_af_endpoint_add_cluster_desc(ep_desc, basic_desc));
    ESP_ERROR_CHECK(
        ezb_af_endpoint_add_cluster_desc(ep_desc, ezb_zcl_identify_create_cluster_desc(&identify_cfg, EZB_ZCL_CLUSTER_SERVER)));
    /* Clusters cliente: el coordinador recibe (no mide) temperatura y humedad */
    ESP_ERROR_CHECK(ezb_af_endpoint_add_cluster_desc(
        ep_desc, ezb_zcl_temperature_measurement_create_cluster_desc(NULL, EZB_ZCL_CLUSTER_CLIENT)));
    ESP_ERROR_CHECK(ezb_af_endpoint_add_cluster_desc(
        ep_desc, ezb_zcl_rel_humidity_measurement_create_cluster_desc(NULL, EZB_ZCL_CLUSTER_CLIENT)));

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

    ESP_ERROR_CHECK(esp_zigbee_create_coordinator_device());

    ESP_ERROR_CHECK(esp_zigbee_start(false));

    esp_zigbee_launch_mainloop();

    esp_zigbee_deinit();

    vTaskDelete(NULL);
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_LOGI(TAG, "Iniciando el coordinador Zigbee (canal primario %d)", CONFIG_ZB_MESH_PRIMARY_CHANNEL);
    xTaskCreate(esp_zigbee_stack_main_task, "Zigbee_main", 4096, NULL, 5, NULL);
}
