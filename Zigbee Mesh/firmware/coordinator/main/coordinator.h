/*
 * Zigbee Mesh - Coordinador (ZC)
 *
 * Basado en el ejemplo HA_thermostat de esp-zigbee-sdk v2
 * (Public Domain / CC0).
 */

#pragma once

#define ESP_ZIGBEE_PRIMARY_CHANNEL_MASK   (1U << CONFIG_ZB_MESH_PRIMARY_CHANNEL)
#define ESP_ZIGBEE_SECONDARY_CHANNEL_MASK CONFIG_ZB_MESH_SECONDARY_CHANNEL_MASK

#define ESP_ZIGBEE_COORDINATOR_EP_ID CONFIG_ZB_MESH_ZC_ENDPOINT
#define ESP_ZIGBEE_PERMIT_JOIN_SEC   (180) /* tiempo que la red queda abierta */
#define ESP_ZIGBEE_MAX_NODES         (16)  /* nodos que recuerda el coordinador */

#define ESP_ZIGBEE_STORAGE_PARTITION_NAME "nvs"

#define ESP_MANUFACTURER_NAME "\x05""ITSUR"
#define ESP_MODEL_IDENTIFIER  "\x0e""ZM-Coordinador"

#define ESP_ZIGBEE_ZC_CONFIG()                          \
    {                                                   \
        .device_type = EZB_NWK_DEVICE_TYPE_COORDINATOR, \
        .install_code_policy = false,                   \
        .zczr_config = {                                \
            .max_children = 10,                         \
        },                                              \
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
        .device_config = ESP_ZIGBEE_ZC_CONFIG(),         \
        .platform_config = ESP_ZIGBEE_PLATFORM_CONFIG(), \
    };
