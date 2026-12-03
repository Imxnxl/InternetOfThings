# Informe técnico

## ESP32: Conexiones Wi‑Fi y lectura de la configuración IP

**Práctica:** crear un proyecto ESP-IDF que conecte el ESP32 a una red Wi‑Fi configurada con `idf.py menuconfig`, usando `example_connect()` del componente `protocol_examples_common`, y que muestre la dirección IP, la máscara de red y la puerta de enlace obtenidas.

**Código y datos:** ver el `README.md` de esta carpeta, en el repositorio [github.com/Imxnxl/InternetOfThings](https://github.com/Imxnxl/InternetOfThings).

---

## 1. Introducción y objetivo

Casi todo dispositivo IoT necesita una red IP para enviar datos a un servidor o recibir órdenes.
En los microcontroladores de Espressif, la forma más común de obtenerla es el **Wi‑Fi** integrado:
el chip se une como estación (*station*, STA) a un punto de acceso, igual que un teléfono, y el
router le asigna por DHCP una dirección IP, una máscara de red y una puerta de enlace.

ESP-IDF trae para esto el driver `esp_wifi`, la capa de red `esp_netif` (sobre lwIP) y, para los
ejemplos, el componente `protocol_examples_common`, cuya función `example_connect()` hace toda la
conexión con los datos que se capturan en `menuconfig`.

**Objetivo general.** Conectar el ESP32 a una red Wi‑Fi con ESP-IDF y leer la configuración IP
que le asigna la red.

**Objetivos específicos.**

1. Revisar la documentación de `esp_wifi` y de `nvs_flash` y su papel en la conexión.
2. Crear un proyecto ESP-IDF que agregue `protocol_examples_common` con `EXTRA_COMPONENT_DIRS`.
3. Configurar la red con `idf.py menuconfig` y compilar el firmware.
4. Obtener y mostrar la IP, la máscara de red y la puerta de enlace de la interfaz.
5. Documentar la evidencia de funcionamiento.

## 2. Marco teórico

### 2.1 Modos de Wi‑Fi del ESP32

El driver `esp_wifi` permite tres modos: **estación** (STA, se conecta a un router), **punto de
acceso** (AP, crea su propia red) y ambos a la vez (APSTA). En esta práctica se usa STA. La
conexión pasa por tres etapas:

1. **Escaneo:** el chip busca el SSID configurado en los canales de 2.4 GHz.
2. **Autenticación y asociación:** negocia la seguridad (WPA2/WPA3-Personal) con la contraseña.
3. **Configuración IP:** el cliente DHCP pide una dirección al router.

### 2.2 Modelo de eventos

El driver no bloquea: avisa de cada paso con **eventos** en el *event loop* por defecto
(`esp_event_loop_create_default()`). Los más importantes son `WIFI_EVENT_STA_START`,
`WIFI_EVENT_STA_CONNECTED`, `WIFI_EVENT_STA_DISCONNECTED` y, cuando el DHCP termina,
`IP_EVENT_STA_GOT_IP`, que trae la IP, la máscara y el gateway.

### 2.3 esp_netif

`esp_netif` es la capa entre el driver y la pila TCP/IP lwIP. Cada interfaz de red (estación Wi‑Fi,
AP, Ethernet) es un objeto `esp_netif_t`, identificado por una clave: la estación Wi‑Fi por defecto
es **`"WIFI_STA_DEF"`** y la Ethernet por defecto **`"ETH_DEF"`**. Con
`esp_netif_get_handle_from_ifkey()` se obtiene la interfaz y con `esp_netif_get_ip_info()` su
estructura `esp_netif_ip_info_t`:

| Campo | Significado |
|---|---|
| `ip` | Dirección IPv4 asignada al dispositivo |
| `netmask` | Máscara: qué parte de la dirección identifica a la red y cuál al equipo |
| `gw` | Puerta de enlace (*gateway*): el router al que se envía todo lo que sale de la red local |

Las macros `IP2STR()` e `IPSTR` separan la dirección en sus cuatro bytes para imprimirla.

### 2.4 NVS (almacenamiento no volátil)

NVS (*Non-Volatile Storage*) es un almacén clave-valor en una partición de la memoria flash. El
driver Wi‑Fi lo usa para guardar los datos de calibración del radio (PHY) y, por defecto, la
configuración de la conexión (`example_connect()` la deja solo en RAM con
`esp_wifi_set_storage(WIFI_STORAGE_RAM)`). Por eso **`nvs_flash_init()` debe llamarse antes de
iniciar el Wi‑Fi**. Si la partición está llena
(`ESP_ERR_NVS_NO_FREE_PAGES`) o la escribió otra versión de ESP-IDF
(`ESP_ERR_NVS_NEW_VERSION_FOUND`), se borra con `nvs_flash_erase()` y se inicializa de nuevo.

### 2.5 protocol_examples_common

Es un componente de los ejemplos de ESP-IDF que no se incluye por defecto en un proyecto; por eso
se agrega con `EXTRA_COMPONENT_DIRS` en el `CMakeLists.txt` raíz. Aporta:

- `example_connect()`: inicia la interfaz elegida (Wi‑Fi, Ethernet, Thread o PPP), conecta y
  **espera a tener IP**; reintenta si la conexión falla.
- El menú **Example Connection Configuration** de `menuconfig`, donde se escriben el SSID y la
  contraseña (`CONFIG_EXAMPLE_WIFI_SSID`, `CONFIG_EXAMPLE_WIFI_PASSWORD`).

![Figura 1. Secuencia de la conexión: de app_main() a la impresión de la configuración IP.](evidencias/fig1_flujo_conexion.png)

## 3. Materiales y entorno

| Elemento | Detalle |
|---|---|
| Placa | ESP32‑C6 (Wi‑Fi 6 en 2.4 GHz) |
| Framework | ESP-IDF v6.0.2; toolchains `riscv32-esp-elf` y `xtensa-esp-elf` 15.2.0 |
| Emulador | QEMU de Espressif 9.2.2 (`qemu-system-xtensa`, máquina `esp32`) |
| Editor | Visual Studio Code con la extensión ESP-IDF |

## 4. Desarrollo

### 4.1 Proyecto y componente de ejemplos

Se creó el proyecto `firmware/wifi_info` y en su `CMakeLists.txt` raíz se agregó la línea pedida,
**antes** de incluir `project.cmake`, para que el sistema de compilación encuentre el componente:

```cmake
cmake_minimum_required(VERSION 3.22)

set(EXTRA_COMPONENT_DIRS $ENV{IDF_PATH}/examples/common_components/protocol_examples_common)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(wifi_info)
```

Con `MINIMAL_BUILD` solo se compilan los componentes que pide `main`, así que su
`CMakeLists.txt` los declara:

```cmake
idf_component_register(SRCS "wifi_info.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_wifi esp_netif esp_event nvs_flash protocol_examples_common)
```

### 4.2 Configuración con menuconfig

```powershell
cd firmware\wifi_info
idf.py menuconfig
```

En **Example Connection Configuration** se marca *connect using WiFi interface* y se escriben el
**WiFi SSID** y el **WiFi Password** de la red. Se desactivó *Obtain IPv6 address* para que
`example_connect()` solo espere la dirección IPv4, que es la que se muestra. `menuconfig` guarda
los valores en `sdkconfig`; ese archivo no se sube al repositorio para no publicar la contraseña.
Los valores fijos del proyecto (chip `esp32c6`, Wi‑Fi sí, Ethernet e IPv6 no) están en
`sdkconfig.defaults`.

![Figura 4. Configuración Wi‑Fi que escribe menuconfig en sdkconfig. En la compilación del repositorio quedan el SSID y la contraseña de ejemplo; en la placa se usan los de la red real.](evidencias/fig4_menuconfig_sdkconfig.png)

### 4.3 Código

El programa sigue el código de la práctica, con la información adicional pedida (máscara de red y
puerta de enlace) y algunas correcciones:

```c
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
```

### 4.4 Cambios respecto al código de la práctica

| En la práctica | En el proyecto | Por qué |
|---|---|---|
| `nvs_flash_init();` sin revisar el resultado | `iniciar_nvs()`: borra y reintenta si la partición está llena o es de otra versión | Es lo que recomienda la documentación de NVS; si no, el Wi‑Fi falla al arrancar |
| `esp_netif_init()`, `esp_event_loop_create_default()` y `example_connect()` sin revisar | Envueltos en `ESP_ERROR_CHECK()` | Un fallo se ve en el monitor con el nombre del error en lugar de seguir con datos inválidos |
| `printf("IP : %d.%d.%d.%d\n ", ...)` con un espacio después de `\n` y un `};` sobrante | `printf("IP : " IPSTR "\n", ...)` | El espacio desalineaba la línea siguiente y el `};` no compila dentro de la función |
| Solo IP, máscara y gateway | Se agregan la MAC de la interfaz y el SSID, canal y RSSI del punto de acceso | Ayudan a comprobar a qué red se conectó y con qué señal |
| Clave fija `"WIFI_STA_DEF"` | `CLAVE_INTERFAZ` según `menuconfig` | Permite correr el mismo código en el emulador, que solo tiene Ethernet (sección 5.3) |

### 4.5 Compilación y grabado

```powershell
idf.py all        # alias de build: configura y compila
idf.py build
idf.py -p COMx flash monitor
```

`idf.py all` e `idf.py build` hacen lo mismo (`all` es un alias); la segunda ejecución ya no
recompila nada si no hubo cambios.

## 5. Resultados

### 5.1 Compilación para el ESP32‑C6

El firmware compiló **sin errores ni advertencias**. La imagen `wifi_info.bin` ocupa 895,440 bytes
(`0xda9d0`) y deja libre el 15 % de la partición de aplicación de 1 MB; la mayor parte del tamaño
corresponde al driver Wi‑Fi y a lwIP. La salida completa está en
`docs/evidencias/esp32c6_build.txt` y `esp32c6_size.txt`.

![Figura 2. Salida de idf.py build para el ESP32‑C6.](evidencias/fig2_esp32c6_build.png)

![Figura 3. Salida de idf.py size: uso de memoria del firmware con Wi‑Fi.](evidencias/fig3_esp32c6_size.png)

### 5.2 Ejecución: lo que se espera en la placa

Con la red configurada y la placa grabada, el monitor serie debe mostrar los eventos de conexión
de `protocol_examples_common` y después el bloque del programa, con los valores que asigne el
router de la red usada (por ejemplo, una IP `192.168.x.y`, máscara `255.255.255.0` y gateway
`192.168.x.1`):

```text
I (...) example_connect: Connecting to <SSID>...
I (...) example_connect: Waiting for IP(s)
I (...) esp_netif_handlers: example_netif_sta ip: ..., mask: ..., gw: ...
I (...) example_connect: Got IPv4 event: Interface "example_netif_sta" address: ...
************************************************************
Interfaz  : WIFI_STA_DEF
SSID      : <SSID>
Canal     : <1-13>
RSSI      : <dBm>
MAC       : ...
IP        : ...
Net mask  : ...
Gateway   : ...
************************************************************
```

Este bloque es la salida esperada y no un registro real: la placa no estaba disponible al hacer el
informe (sección 5.4).

### 5.3 Ejecución real en el emulador QEMU

Para comprobar que el código funciona de principio a fin sin la placa, se ejecutó en **QEMU**, el
emulador de Espressif. QEMU emula un ESP32 (no el C6) y **no emula el radio Wi‑Fi**, así que se
compiló una variante (`sdkconfig.qemu`) en la que `example_connect()` usa la Ethernet emulada
(OpenCores Ethernet) en lugar del Wi‑Fi. Todo lo demás es el mismo programa: NVS, `esp_netif`, el
*event loop*, `example_connect()`, el DHCP y la lectura con `esp_netif_get_ip_info()`. La red de
QEMU en modo usuario incluye un servidor DHCP que asigna la dirección `10.0.2.15` con gateway
`10.0.2.2`.

```powershell
idf.py -B build_qemu -D SDKCONFIG=build_qemu/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.qemu set-target esp32 build
python -m esptool --chip esp32 merge-bin --fill-flash-size 4MB -o qemu_flash.bin "@build_qemu/flash_args"
qemu-system-xtensa -nographic -machine esp32 -m 4M -drive file=qemu_flash.bin,if=mtd,format=raw -nic user,model=open_eth
```

![Figura 5. Monitor serie real de la ejecución en QEMU: el programa obtiene la configuración IP por DHCP y la imprime.](evidencias/fig5_qemu_monitor.png)

| Dato | Valor obtenido en QEMU |
|---|---|
| Interfaz | `ETH_DEF` |
| MAC | `52:54:00:12:34:56` |
| IP | `10.0.2.15` |
| Net mask | `255.255.255.0` |
| Gateway | `10.0.2.2` |

Los tres mensajes `E (...)` sobre el filtro de multicast los produce la Ethernet emulada de QEMU,
que no implementa filtros de dirección MAC; no afectan a la conexión ni aparecen con Wi‑Fi. El
registro completo está en `docs/evidencias/qemu_esp32_monitor.txt`.

### 5.4 Prueba en la placa

Pendiente: no se tuvo la placa ESP32‑C6 conectada durante la práctica, así que no hay registro del
monitor con Wi‑Fi real. Para completarla: escribir el SSID y la contraseña en `menuconfig`, grabar
con `idf.py -p COMx flash monitor` y agregar aquí la captura del monitor con el bloque de la
sección 5.2.

### 5.5 Limitaciones

- La ejecución en QEMU valida el programa y la obtención de IP por DHCP, pero por Ethernet: la
  parte propia del Wi‑Fi (escaneo, autenticación WPA2 y asociación) solo se comprueba en la placa.
- QEMU emula el ESP32 clásico (Xtensa); el firmware para el ESP32‑C6 (RISC‑V) se compiló pero no
  se ejecutó.
- `example_connect()` reintenta 6 veces (`CONFIG_EXAMPLE_WIFI_CONN_MAX_RETRY`) y, si no logra
  conectar, devuelve error y `ESP_ERROR_CHECK` reinicia la placa.

## 6. Conclusiones

- `example_connect()` resume en una llamada todo el proceso de conexión (iniciar el driver, aplicar
  SSID y contraseña, conectar, esperar el DHCP y reintentar), lo que permite concentrarse en usar
  la red; para un producto conviene escribir esa lógica a mano con los eventos de Wi‑Fi e IP.
- NVS es un requisito del Wi‑Fi, no solo un lugar para guardar datos del usuario: sin
  `nvs_flash_init()` el driver no arranca, y hay que contemplar el caso de partición llena o de
  otra versión.
- `esp_netif` separa la red del medio físico: el mismo código obtuvo IP, máscara y gateway por
  Wi‑Fi (compilado para el C6) y por Ethernet (ejecutado en QEMU), cambiando solo la clave de la
  interfaz.
- La máscara de red y la puerta de enlace indican si el dispositivo podrá salir de la red local: un
  gateway `0.0.0.0` o una IP `169.254.x.x` señalarían que el DHCP falló.
- Revisar los códigos de error con `ESP_ERROR_CHECK` y guardar las credenciales fuera del
  repositorio (en `sdkconfig`) son prácticas básicas al trabajar con redes en sistemas embebidos.

## Referencias

1. Espressif Systems. *ESP-IDF Programming Guide: Wi-Fi Driver (esp_wifi)*.
   https://docs.espressif.com/projects/esp-idf/en/release-v4.0/api-reference/network/esp_wifi.html
2. Espressif Systems. *ESP-IDF Programming Guide: Non-Volatile Storage Library (nvs_flash)*.
   https://docs.espressif.com/projects/esp-idf/en/release-v4.0/api-reference/storage/nvs_flash.html
3. Espressif Systems. *ESP-IDF Programming Guide v6.0: ESP-NETIF*.
   https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-reference/network/esp_netif.html
4. Espressif Systems. *protocol_examples_common*. https://github.com/espressif/esp-idf/tree/master/examples/common_components/protocol_examples_common
5. Espressif Systems. *QEMU Emulator (ESP-IDF Guide)*. https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/tools/qemu.html
