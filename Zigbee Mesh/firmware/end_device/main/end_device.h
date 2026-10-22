/*
 * Zigbee Mesh - End Device sleepy (ZED)
 *
 * Basado en el ejemplo deep_sleep_end_device de esp-zigbee-sdk v2
 * (Public Domain / CC0).
 */

#pragma once

#define ESP_ZIGBEE_PRIMARY_CHANNEL_MASK   (1U << CONFIG_ZB_MESH_PRIMARY_CHANNEL)
#define ESP_ZIGBEE_SECONDARY_CHANNEL_MASK CONFIG_ZB_MESH_SECONDARY_CHANNEL_MASK

#define ESP_ZIGBEE_SENSOR_EP_ID     (10)
#define ESP_ZED_AWAKE_AFTER_TX_MS   (2000) /* margen para que salgan los reportes antes de dormir */

#define ESP_TEMP_SENSOR_MIN_VALUE (-40) /* rango declarado en el cluster (°C) */
#define ESP_TEMP_SENSOR_MAX_VALUE (80)

#define ESP_ZIGBEE_STORAGE_PARTITION_NAME "nvs"

#define ESP_MANUFACTURER_NAME "\x05""ITSUR"
#define ESP_MODEL_IDENTIFIER  "\x0c""ZM-EndDevice"

#define ESP_ZIGBEE_ZED_CONFIG()                         \
    {                                                   \
        .device_type = EZB_NWK_DEVICE_TYPE_END_DEVICE,  \
        .install_code_policy = false,                   \
        .zed_config = {                                 \
            .ed_timeout = EZB_NWK_ED_TIMEOUT_64MIN,     \
            .keep_alive = 4000,                         \
        },                                              \
    }

#if CONFIG_SOC_IEEE802154_SUPPORTED
#define ESP_ZIGBEE_PLATFORM_CONFIG()                                 \
    {                                                                \
        .storage_partition_name = ESP_ZIGBEE_STORAGE_PARTITION_NAME, \
        .radio_config =                                              \
            {                                                        \
                .radio_mode = ESP_ZIGBEE_RADIO_MODE_NATIVE,          \
            },                                                       \
    }
#else
#error "Este proyecto requiere un SoC con radio IEEE 802.15.4 nativa (ESP32-C6)"
#endif

#define ESP_ZIGBEE_DEFAULT_CONFIG()                      \
    {                                                    \
        .device_config = ESP_ZIGBEE_ZED_CONFIG(),        \
        .platform_config = ESP_ZIGBEE_PLATFORM_CONFIG(), \
    };
