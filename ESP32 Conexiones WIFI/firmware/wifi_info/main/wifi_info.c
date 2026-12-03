/*
 * ESP32: Conexiones Wi-Fi
 *
 * Conecta la placa a la red Wi-Fi configurada en menuconfig (con
 * example_connect() de protocol_examples_common) y muestra la informacion de
 * la conexion: IP, mascara de red y puerta de enlace, ademas de los datos del
 * punto de acceso (SSID, canal y RSSI) y la MAC de la interfaz.
 */
#include <stdio.h>
#include "esp_err.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "protocol_examples_common.h"

static const char *TAG = "wifi_info";

#if CONFIG_EXAMPLE_CONNECT_WIFI
#define CLAVE_INTERFAZ "WIFI_STA_DEF"   /* interfaz estacion Wi-Fi por defecto */
#else
#define CLAVE_INTERFAZ "ETH_DEF"        /* solo en el emulador QEMU (Ethernet) */
#endif

/* NVS: Wi-Fi guarda ahi su calibracion y configuracion. Si la particion esta
 * llena o es de otra version, se borra y se vuelve a inicializar. */
static void iniciar_nvs(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

#if CONFIG_EXAMPLE_CONNECT_WIFI
static void mostrar_punto_de_acceso(void)
{
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        printf("SSID      : %s\n", (const char *)ap.ssid);
        printf("Canal     : %d\n", ap.primary);
        printf("RSSI      : %d dBm\n", ap.rssi);
    }
}
#endif

void app_main(void)
{
    iniciar_nvs();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    /* Se conecta con el SSID/contrasena de menuconfig y espera la IP (DHCP) */
    ESP_ERROR_CHECK(example_connect());

    esp_netif_t *netif = esp_netif_get_handle_from_ifkey(CLAVE_INTERFAZ);
    if (netif == NULL) {
        printf("No hay interfaz\n");
        return;
    }

    esp_netif_ip_info_t ip_info;
    ESP_ERROR_CHECK(esp_netif_get_ip_info(netif, &ip_info));

    uint8_t mac[6];
    esp_netif_get_mac(netif, mac);

    printf("************************************************************\n");
    printf("Interfaz  : %s\n", CLAVE_INTERFAZ);
#if CONFIG_EXAMPLE_CONNECT_WIFI
    mostrar_punto_de_acceso();
#endif
    printf("MAC       : " MACSTR "\n", MAC2STR(mac));
    printf("IP        : " IPSTR "\n", IP2STR(&ip_info.ip));
    printf("Net mask  : " IPSTR "\n", IP2STR(&ip_info.netmask));
    printf("Gateway   : " IPSTR "\n", IP2STR(&ip_info.gw));
    printf("************************************************************\n");

    ESP_LOGI(TAG, "Conexion lista");
}
