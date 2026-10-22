/*
 * Zigbee Mesh - Router (ZR)
 *
 * Basado en el ejemplo HA_temperature_sensor de esp-zigbee-sdk v2
 * (Public Domain / CC0). No existe ejemplo oficial de router: se cambia
 * device_type a EZB_NWK_DEVICE_TYPE_ROUTER y se usa la biblioteca ZC/ZR.
 */

#pragma once

#define ESP_ZIGBEE_PRIMARY_CHANNEL_MASK   (1U << CONFIG_ZB_MESH_PRIMARY_CHANNEL)
#define ESP_ZIGBEE_SECONDARY_CHANNEL_MASK CONFIG_ZB_MESH_SECONDARY_CHANNEL_MASK

#define ESP_ZIGBEE_SENSOR_EP_ID    (10)
#define ESP_ZIGBEE_PERMIT_JOIN_SEC (180)

#define ESP_TEMP_SENSOR_MIN_VALUE (-40) /* rango declarado en el cluster (°C) */
#define ESP_TEMP_SENSOR_MAX_VALUE (80)

#define ESP_ZIGBEE_STORAGE_PARTITION_NAME "nvs"

#define ESP_MANUFACTURER_NAME "\x05""ITSUR"
#define ESP_MODEL_IDENTIFIER  "\x09""ZM-Router"

#define ESP_ZIGBEE_ZR_CONFIG()                     \
    {                                              \
        .device_type = EZB_NWK_DEVICE_TYPE_ROUTER, \
        .install_code_policy = false,              \
        .zczr_config = {                           \
            .max_children = 10,                    \
        },                                         \
    }

#if CONFIG_SOC_IEEE802154_SUPPORTED
#define ESP_ZIGBEE_PLATFORM_CONFIG()                                 \
    {                                                                \
        .storage_partition_name = ESP_ZIGBEE_STORAGE_PARTITION_NAME, \
        .radio_config = {                                            \
            .radio_mode = ESP_ZIGBEE_RADIO_MODE_NATIVE,              \
        },                                                           \
    }
#else
#error "Este proyecto requiere un SoC con radio IEEE 802.15.4 nativa (ESP32-C6)"
#endif

#define ESP_ZIGBEE_DEFAULT_CONFIG()                      \
    {                                                    \
        .device_config = ESP_ZIGBEE_ZR_CONFIG(),         \
        .platform_config = ESP_ZIGBEE_PLATFORM_CONFIG(), \
    };
