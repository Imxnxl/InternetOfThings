# Informe técnico

## bleprph: control del LED RGB y envío del botón BOOT por Bluetooth LE con el ESP32‑C6

**Práctica:** modificar el ejemplo `bleprph` de ESP-IDF para que un celular con nRF Connect controle por BLE el LED RGB direccionable de la ESP32‑C6‑DevKitC‑1 (GPIO 8) y reciba como notificación el estado del botón BOOT (GPIO 9).

**Código y datos:** ver el `README.md` de esta carpeta, en el repositorio [github.com/Imxnxl/InternetOfThings](https://github.com/Imxnxl/InternetOfThings).

---

## 1. Introducción y objetivo

Bluetooth Low Energy (BLE) es la forma más directa de comunicar un dispositivo IoT con un teléfono:
no necesita infraestructura de red, consume poca energía y todos los celulares actuales lo
incluyen. El ESP32‑C6 integra un radio BLE 5 y ESP-IDF trae la pila **NimBLE** junto con ejemplos
listos para usar, entre ellos `bleprph`, un periférico con un servicio GATT propio.

En esta práctica se partió de ese ejemplo y se le agregaron dos funciones que cubren los dos
sentidos de la comunicación:

1. **Celular → placa (Write).** Un byte escrito desde nRF Connect en la característica del
   servicio cambia el color del LED RGB WS2812 de la placa.
2. **Placa → celular (Notify).** Cada vez que se presiona o suelta el botón BOOT, la placa envía
   su estado al celular sin que éste lo pida.

**Objetivo general.** Establecer una comunicación BLE bidireccional entre la ESP32‑C6‑DevKitC‑1 y
un teléfono, usando una característica GATT para recibir comandos y enviar eventos.

**Objetivos específicos.**

1. Explicar los conceptos de BLE (GAP, GATT, características y notificaciones) que usa la práctica.
2. Integrar el componente oficial `espressif/led_strip` para manejar el LED WS2812.
3. Conectar la escritura BLE con el LED y el botón BOOT con las notificaciones.
4. Compilar el firmware y comprobar su funcionamiento, documentando la evidencia.

## 2. Marco teórico

### 2.1 GAP: anuncio y conexión

GAP (*Generic Access Profile*) define cómo se descubren y se conectan los dispositivos. La placa
actúa como **periférico**: emite paquetes de anuncio (*advertising*) con el nombre
`nimble-bleprph`. El celular actúa como **central**: escanea, encuentra ese nombre y abre una
conexión. Cada conexión queda identificada por un número, el *connection handle*, que la pila
entrega en el evento `BLE_GAP_EVENT_CONNECT` y que hace falta para enviar datos por iniciativa de
la placa.

### 2.2 GATT: servicios y características

Una vez conectados, los datos se intercambian con GATT (*Generic Attribute Profile*). La placa es
el **servidor GATT** y expone una tabla de atributos organizada así:

- **Servicio:** un grupo de datos relacionados, identificado por un UUID. El de `bleprph` es
  personalizado (128 bits): `59462f12-9543-9999-12c8-58b459a2712d`. Como no es un servicio
  estándar, nRF Connect lo muestra como *Unknown Service*.
- **Característica:** un valor dentro del servicio, con su propio UUID
  (`33333333-2222-2222-1111-111100000000`) y unas **propiedades** que dicen qué se puede hacer con
  él: `READ`, `WRITE`, `NOTIFY`, `INDICATE`.
- **Descriptor CCCD:** un atributo de la característica que el cliente escribe para suscribirse a
  notificaciones o indicaciones.

### 2.3 Escritura y notificación

En una **escritura** (*Write*) el cliente envía un valor y la pila NimBLE llama a la función de
acceso del servidor, `gatt_svc_access()`, con la operación `BLE_GATT_ACCESS_OP_WRITE_CHR`. Ahí el
firmware copia los bytes y decide qué hacer con ellos.

En una **notificación** (*Notify*) es el servidor quien envía un valor al cliente, sin acuse de
recibo. Sirve para eventos como “se presionó el botón”: el celular no tiene que preguntar cada
cierto tiempo. En NimBLE se envía con `ble_gatts_notify_custom(conn_handle, val_handle, om)`,
donde `om` es un búfer `os_mbuf` con los datos.

### 2.4 NimBLE y el ejemplo bleprph

NimBLE es la pila BLE ligera de Apache Mynewt incluida en ESP-IDF. En `bleprph`:

- `main/main.c` inicializa NVS, la pila y el anuncio, y atiende los eventos GAP en
  `bleprph_gap_event()`.
- `main/gatt_svr.c` declara la tabla de servicios `gatt_svr_svcs[]` y la función de acceso
  `gatt_svc_access()`.

### 2.5 LED RGB direccionable WS2812

El LED de la ESP32‑C6‑DevKitC‑1 no se enciende con un nivel alto en un GPIO: es un **WS2812**
(NeoPixel), un LED con controlador integrado que recibe 24 bits de color (verde, rojo, azul) por un
solo cable, codificados en pulsos de duración muy precisa (del orden de 0.4 y 0.8 µs). Para
generarlos se usa el componente `espressif/led_strip`, que se apoya en el periférico **RMT** del
microcontrolador; así la CPU no tiene que temporizar cada bit.

### 2.6 Botón BOOT y anti-rebote

El botón BOOT está en el **GPIO 9** con resistencia *pull-up*: se lee `1` en reposo y `0` al
presionarlo (lógica inversa). Al cerrar o abrir un contacto mecánico la señal rebota durante unos
milisegundos, por lo que el firmware confirma cada cambio leyendo de nuevo el pin 50 ms después.

## 3. Materiales y entorno

| Elemento | Detalle |
|---|---|
| Placa | ESP32‑C6‑DevKitC‑1: LED WS2812 en GPIO 8, botón BOOT en GPIO 9 |
| Framework | ESP-IDF v6.0.2 con la pila NimBLE; toolchain `riscv32-esp-elf` 15.2.0 |
| Componente | `espressif/led_strip` ^3.0.0 (se resolvió la 3.1.1) |
| Aplicación móvil | nRF Connect for Mobile |
| Editor | Visual Studio Code con la extensión ESP-IDF |

## 4. Desarrollo

### 4.1 Proyecto y dependencia del LED

Se copió `examples/bluetooth/nimble/bleprph` de ESP-IDF v6.0.2 en `firmware/bleprph/`, se fijó el
chip y se agregó la biblioteca del LED:

```bash
idf.py set-target esp32c6
idf.py add-dependency "espressif/led_strip^3.0.0"
```

El manifiesto `main/idf_component.yml` queda con las dos dependencias:

```yaml
dependencies:
  nimble_peripheral_utils:
    path: ${IDF_PATH}/examples/bluetooth/nimble/common/nimble_peripheral_utils
  espressif/led_strip: "^3.0.0"
```

### 4.2 LED RGB (`main/main.c`)

`configurar_led()` crea el controlador sobre el RMT a 10 MHz con un solo LED y lo deja apagado.
`controlar_led_rgb()` traduce el byte recibido en un color; el brillo se limita a 50 de 255 para
no deslumbrar.

```c
#include "led_strip.h"
#include "driver/gpio.h"

#define BLINK_GPIO        8   /* LED RGB WS2812 de la ESP32-C6-DevKitC-1 */
#define BOOT_BUTTON_GPIO  9   /* Boton BOOT (activo en bajo) */

static led_strip_handle_t led_strip;

void configurar_led(void)
{
    led_strip_config_t strip_config = {
        .strip_gpio_num = BLINK_GPIO,
        .max_leds = 1,
    };
    led_strip_rmt_config_t rmt_config = {
        .resolution_hz = 10 * 1000 * 1000, /* 10 MHz */
    };
    ESP_ERROR_CHECK(led_strip_new_rmt_device(&strip_config, &rmt_config, &led_strip));
    led_strip_clear(led_strip); /* Inicia apagado */
}

void controlar_led_rgb(uint8_t comando)
{
    switch (comando) {
    case 1: /* Azul */
        led_strip_set_pixel(led_strip, 0, 0, 0, 50);
        led_strip_refresh(led_strip);
        break;
    case 2: /* Verde */
        led_strip_set_pixel(led_strip, 0, 0, 50, 0);
        led_strip_refresh(led_strip);
        break;
    case 3: /* Rojo */
        led_strip_set_pixel(led_strip, 0, 50, 0, 0);
        led_strip_refresh(led_strip);
        break;
    default: /* 0x00 u otro valor: apagar */
        led_strip_clear(led_strip);
        break;
    }
    ESP_LOGI("LED", "Comando recibido: 0x%02X", comando);
}
```

### 4.3 Del Write al LED (`main/gatt_svr.c`)

En `gatt_svc_access()`, dentro de `BLE_GATT_ACCESS_OP_WRITE_CHR`, el ejemplo copia el byte recibido
en `gatt_svr_chr_val`. Justo después se llama a la función del LED, solo si la escritura fue
válida:

```c
extern void controlar_led_rgb(uint8_t comando);
extern uint16_t conn_handle_actual;

/* ... dentro de gatt_svc_access() ... */
        if (attr_handle == gatt_svr_chr_val_handle) {
            rc = gatt_svr_write(ctxt->om,
                                sizeof(gatt_svr_chr_val),
                                sizeof(gatt_svr_chr_val),
                                &gatt_svr_chr_val, NULL);
            /* Practica: aplicar el byte recibido al LED RGB */
            if (rc == 0) {
                controlar_led_rgb(gatt_svr_chr_val);
            }
            ble_gatts_chr_updated(attr_handle);
            MODLOG_DFLT(INFO, "Notification/Indication scheduled for "
                        "all subscribed peers.\n");
            return rc;
        }
```

### 4.4 Del botón al celular (`main/gatt_svr.c` y `main/main.c`)

`enviar_estado_boton()` arma un `os_mbuf` de un byte y lo envía como notificación por la misma
característica. Si no hay conexión no hace nada.

```c
void enviar_estado_boton(uint8_t estado)
{
    if (conn_handle_actual == BLE_HS_CONN_HANDLE_NONE) {
        return; /* nadie conectado */
    }
    struct os_mbuf *om = ble_hs_mbuf_from_flat(&estado, sizeof(estado));
    if (om != NULL) {
        ble_gatts_notify_custom(conn_handle_actual, gatt_svr_chr_val_handle, om);
    }
}
```

El *connection handle* se guarda en `bleprph_gap_event()` al conectar y se borra al desconectar:

```c
uint16_t conn_handle_actual = BLE_HS_CONN_HANDLE_NONE;

    case BLE_GAP_EVENT_CONNECT:
        /* ... */
        if (event->connect.status == 0) {
            conn_handle_actual = event->connect.conn_handle; /* Practica */
            /* ... */
        }

    case BLE_GAP_EVENT_DISCONNECT:
        conn_handle_actual = BLE_HS_CONN_HANDLE_NONE; /* Practica */
        /* ... */
```

Una tarea de FreeRTOS revisa el botón cada 20 ms, aplica el filtro anti-rebote y notifica `0x01`
al presionar y `0x00` al soltar:

```c
void tarea_boton_boot(void *pvParameters)
{
    gpio_reset_pin(BOOT_BUTTON_GPIO);
    gpio_set_direction(BOOT_BUTTON_GPIO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(BOOT_BUTTON_GPIO, GPIO_PULLUP_ONLY);

    int estado_anterior = 1; /* 1 = suelto, 0 = presionado */

    while (1) {
        int estado_actual = gpio_get_level(BOOT_BUTTON_GPIO);
        if (estado_actual != estado_anterior) {
            vTaskDelay(pdMS_TO_TICKS(50)); /* anti-rebote */
            estado_actual = gpio_get_level(BOOT_BUTTON_GPIO);
            if (estado_actual != estado_anterior) {
                estado_anterior = estado_actual;
                uint8_t dato_ble = (estado_actual == 0) ? 0x01 : 0x00;
                ESP_LOGI("BOTON", "BOOT %s -> notificando 0x%02X",
                         dato_ble ? "presionado" : "suelto", dato_ble);
                enviar_estado_boton(dato_ble);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
```

Por último, en `app_main()`, después de arrancar la pila con `nimble_port_freertos_init()`:

```c
    configurar_led();
    xTaskCreate(tarea_boton_boot, "tarea_boton_boot", 2048, NULL, 5, NULL);
```

### 4.5 Diferencias con la guía de la práctica

La guía se escribió para una versión anterior de `bleprph`. En ESP-IDF v6.0.2 el ejemplo cambió y
hubo que adaptar tres puntos:

| La guía dice | En v6.0.2 | Qué se hizo |
|---|---|---|
| Agregar `.val_handle = &notify_chr_handle` y `BLE_GATT_CHR_F_NOTIFY` a la característica | Ya tiene `.val_handle = &gatt_svr_chr_val_handle` y `NOTIFY` / `INDICATE` | No se tocó la tabla; `enviar_estado_boton()` usa `gatt_svr_chr_val_handle` (una característica no admite dos `val_handle`) |
| La escritura copia en `gatt_svr_sec_test_static_val` | Esa variable no existe; el byte se copia en `gatt_svr_chr_val` | Se pasa `gatt_svr_chr_val` a `controlar_led_rgb()` |
| Llamar siempre a `controlar_led_rgb()` | `gatt_svr_write()` devuelve error si la longitud no es 1 byte | Se llama solo si `rc == 0` |

Además, el ejemplo llama a `ble_gatts_chr_updated()` después de cada escritura, así que un
celular suscrito recibe como eco el mismo valor que escribió. No afecta a la práctica, pero
conviene saberlo para no confundirlo con una notificación del botón.

### 4.6 Compilación

```powershell
cd firmware\bleprph
idf.py build
idf.py -p COMx flash monitor
```

## 5. Resultados

### 5.1 Compilación

El firmware compiló para `esp32c6` **sin errores ni advertencias**. La imagen ocupa 680,944 bytes
(`0xa63f0`) y deja libre el 35 % de la partición de aplicación de 1 MB. La salida completa está en
`docs/evidencias/bleprph_build.txt` y `bleprph_size.txt`.

![Figura 1. Salida de idf.py build: imagen bleprph.bin generada.](evidencias/fig1_compilacion_build.png)

![Figura 2. Salida de idf.py size: uso de memoria del firmware.](evidencias/fig2_compilacion_size.png)

### 5.2 Simulación del funcionamiento

Para recorrer la práctica completa sin la placa se hizo un simulador web
(`simulacion/index.html`, se abre directamente en el navegador). Reproduce la placa, una app BLE
tipo nRF Connect y el monitor serie con los mismos UUID, comandos y mensajes que el firmware. Las
figuras 3 a 11 se tomaron automáticamente con `scripts/capturas.py`. **Son capturas de la
simulación, no fotografías de la placa.**

![Figura 3. Simulación: arranque del firmware y anuncio BLE como nimble-bleprph.](evidencias/fig3_sim_arranque.png)

![Figura 4. Simulación: el celular encuentra nimble-bleprph al escanear.](evidencias/fig4_sim_escaneo.png)

![Figura 5. Simulación: conexión establecida; servicio y característica con READ, WRITE, NOTIFY e INDICATE.](evidencias/fig5_sim_conectado.png)

![Figura 6. Simulación: Write 01, LED azul.](evidencias/fig6_sim_led_01_azul.png)

![Figura 7. Simulación: Write 02, LED verde.](evidencias/fig7_sim_led_02_verde.png)

![Figura 8. Simulación: Write 03, LED rojo.](evidencias/fig8_sim_led_03_rojo.png)

![Figura 9. Simulación: Write 00, LED apagado.](evidencias/fig9_sim_led_00_apagado.png)

![Figura 10. Simulación: Notify activo; al presionar BOOT el celular recibe 0x01.](evidencias/fig10_sim_boot_presionado.png)

![Figura 11. Simulación: al soltar BOOT el celular recibe 0x00.](evidencias/fig11_sim_boot_suelto.png)

| Prueba | Entrada | Esperado | Simulación | Placa |
|---|---|---|---|---|
| LED azul | Write `01` | LED azul | Correcto | Pendiente |
| LED verde | Write `02` | LED verde | Correcto | Pendiente |
| LED rojo | Write `03` | LED rojo | Correcto | Pendiente |
| Apagar | Write `00` | LED apagado | Correcto | Pendiente |
| BOOT presionado | Botón | Notify `0x01` | Correcto | Pendiente |
| BOOT suelto | Botón | Notify `0x00` | Correcto | Pendiente |

### 5.3 Prueba en la placa

Pendiente: el firmware no se ha grabado todavía en la ESP32‑C6‑DevKitC‑1, así que no hay fotos ni
registro real del monitor serie. Para completar esta sección: grabar con
`idf.py -p COMx flash monitor`, repetir las pruebas de la tabla anterior con nRF Connect y agregar
aquí las fotos del LED en cada color, las capturas de nRF Connect (Write y Notify) y el registro del
monitor con las líneas `LED: Comando recibido` y `BOTON: BOOT ...`.

### 5.4 Limitaciones

- La simulación comprueba la lógica y el flujo de la práctica, no el radio ni los tiempos del
  WS2812; eso solo se valida en la placa.
- El ejemplo usa una sola característica para todo: el eco de `ble_gatts_chr_updated()` y las
  notificaciones del botón llegan por el mismo canal y con los mismos valores (`0x00`, `0x01`).
- `ble_gatts_notify_custom()` envía aunque el celular no se haya suscrito; nRF Connect solo las
  muestra cuando Notify está activo.

## 6. Conclusiones

- Una sola característica GATT basta para comunicar en los dos sentidos: con `WRITE` el celular
  manda comandos a la placa y con `NOTIFY` la placa avisa de un evento sin que el celular pregunte.
- Separar el hardware (`main.c`) de la lógica BLE (`gatt_svr.c`) con funciones como
  `controlar_led_rgb()` y `enviar_estado_boton()` deja el ejemplo legible y facilita agregar más
  sensores o actuadores.
- El LED WS2812 necesita un protocolo de tiempos precisos; el componente `led_strip` con el RMT lo
  resuelve en hardware y sin cargar a la CPU.
- Para enviar notificaciones hay que guardar el *connection handle* en los eventos GAP, y comprobar
  `BLE_HS_CONN_HANDLE_NONE` evita enviar cuando no hay nadie conectado.
- Un filtro de 50 ms y una revisión cada 20 ms bastan para leer el botón sin rebotes ni
  notificaciones repetidas.
- Las guías hechas para versiones anteriores de ESP-IDF hay que contrastarlas con el ejemplo actual:
  en v6.0.2 cambiaron los nombres de variables y la característica ya traía las propiedades
  necesarias.

## Referencias

1. Espressif Systems. *ESP-IDF Programming Guide v6.0: Bluetooth Low Energy (NimBLE)*.
   https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/
2. Espressif Systems. *Ejemplo bleprph*. https://github.com/espressif/esp-idf/tree/master/examples/bluetooth/nimble/bleprph
3. Espressif Systems. *Componente espressif/led_strip*. https://components.espressif.com/components/espressif/led_strip
4. Espressif Systems. *ESP32-C6-DevKitC-1 User Guide*. https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32c6/esp32-c6-devkitc-1/
5. Apache Mynewt. *NimBLE Host*. https://mynewt.apache.org/latest/network/
6. Bluetooth SIG. *Core Specification 5.4, Vol. 3, Part G: Generic Attribute Profile (GATT)*.
