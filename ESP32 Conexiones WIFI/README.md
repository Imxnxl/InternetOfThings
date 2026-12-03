# ESP32: Conexiones Wi‑Fi

Conexión del ESP32 a una red **Wi‑Fi** en modo estación con **ESP‑IDF v6.0.2**: el SSID y la
contraseña se configuran en `idf.py menuconfig`, `example_connect()` (componente
`protocol_examples_common`) hace la conexión y espera la IP, y el programa lee con `esp_netif` la
**dirección IP**, la **máscara de red** y la **puerta de enlace** que asignó el router.

> **[→ Leer el informe técnico](docs/INFORME_TECNICO.md)**
> · También en Word: [`docs/Informe_tecnico_ESP32_Conexiones_WIFI.docx`](docs/Informe_tecnico_ESP32_Conexiones_WIFI.docx)

| Carpeta / archivo | Qué contiene |
|---|---|
| [`firmware/wifi_info/`](firmware/wifi_info) | Proyecto ESP‑IDF (`main/wifi_info.c`) |
| [`firmware/wifi_info/sdkconfig.qemu`](firmware/wifi_info/sdkconfig.qemu) | Variante para el emulador QEMU (Ethernet emulada, porque QEMU no emula Wi‑Fi) |
| [`scripts/capturas.py`](scripts/capturas.py) | Genera las figuras del informe |
| [`docs/`](docs) | Informe técnico (Markdown y Word) y evidencias |

![Ejecución en QEMU](docs/evidencias/fig5_qemu_monitor.png)

**Estado:**

- **Compila** para `esp32c6` sin advertencias: `wifi_info.bin` ocupa 895,440 B y deja libre el
  15 % de la partición de 1 MB. Salida en [`docs/evidencias/`](docs/evidencias).
- **Se ejecutó en QEMU** (ESP32 emulado): obtuvo por DHCP IP `10.0.2.15`, máscara
  `255.255.255.0` y gateway `10.0.2.2` y las imprimió. El registro real está en
  [`docs/evidencias/qemu_esp32_monitor.txt`](docs/evidencias/qemu_esp32_monitor.txt).
- **Falta la prueba con Wi‑Fi real en la placa** (no estuvo disponible).

El enunciado del profesor no se sube al repositorio, igual que en las prácticas anteriores.

---

## Cómo ponerlo en marcha

### 1. ESP‑IDF v6.0.2

```powershell
. C:\esp\v6.0.2\esp-idf\export.ps1
```

Para instalarlo en otro equipo: ver el `README.md` de
[`BLE bleprph control del LED interno`](<../BLE bleprph control del LED interno>).

### 2. Configurar la red

```powershell
cd firmware\wifi_info
idf.py menuconfig
```

**Example Connection Configuration** → *WiFi SSID* y *WiFi Password*. Se guardan en `sdkconfig`,
que **no se sube** al repositorio para no publicar la contraseña. El resto ya viene en
`sdkconfig.defaults` (chip `esp32c6`, Wi‑Fi sí, Ethernet e IPv6 no).

El `CMakeLists.txt` raíz trae la línea de la práctica que agrega el componente de los ejemplos:

```cmake
set(EXTRA_COMPONENT_DIRS $ENV{IDF_PATH}/examples/common_components/protocol_examples_common)
```

### 3. Compilar, grabar y ver la IP

```powershell
idf.py build                     # o idf.py all (es un alias)
idf.py -p COMx flash monitor
```

El monitor muestra:

```text
************************************************************
Interfaz  : WIFI_STA_DEF
SSID      : <red>
Canal     : <canal>
RSSI      : <dBm>
MAC       : ...
IP        : ...
Net mask  : ...
Gateway   : ...
************************************************************
```

### 4. Probar sin placa en QEMU

QEMU emula el ESP32 clásico y no tiene Wi‑Fi, así que la variante usa la Ethernet emulada; el resto
del programa es el mismo. `qemu-system-xtensa` viene en
`C:\Espressif\dist\qemu-xtensa-softmmu-*.tar.xz` (o `python %IDF_PATH%\tools\idf_tools.py install qemu-xtensa`).

```powershell
idf.py -B build_qemu -D SDKCONFIG=build_qemu/sdkconfig -D SDKCONFIG_DEFAULTS=sdkconfig.qemu set-target esp32 build
python -m esptool --chip esp32 merge-bin --fill-flash-size 4MB -o qemu_flash.bin "@build_qemu/flash_args"
qemu-system-xtensa -nographic -machine esp32 -m 4M -drive file=qemu_flash.bin,if=mtd,format=raw -nic user,model=open_eth
```

Para salir de QEMU: `Ctrl + A`, luego `X`. Los tres `E (...)` sobre el filtro de multicast son de la
Ethernet emulada y no afectan.

### 5. Regenerar las figuras y el informe en Word

```powershell
pip install playwright
python scripts\capturas.py          # figuras en docs/evidencias (necesita firmware/wifi_info/sdkconfig)
python scripts\informe_a_docx.py    # docs/Informe_tecnico_ESP32_Conexiones_WIFI.docx
```

`capturas.py` tapa el SSID y la contraseña si no son los de ejemplo. `informe_a_docx.py` usa
pandoc (`winget install JohnMacFarlane.Pandoc`).

---

## Problemas previstos

| Lo que aparece | Causa | Solución |
|---|---|---|
| `example_connect: Wi-Fi disconnected 201, trying to reconnect...` | No encuentra el SSID | Revise el nombre en `menuconfig`; el ESP32‑C6 solo ve redes de 2.4 GHz |
| `Wi-Fi disconnected 15` o `204` | Contraseña incorrecta | Corríjala en `menuconfig` |
| `WiFi Connect failed 6 times, stop reconnect.` y reinicio | `example_connect()` devolvió error y `ESP_ERROR_CHECK` reinicia | Revise red y contraseña; el número de intentos está en `CONFIG_EXAMPLE_WIFI_CONN_MAX_RETRY` |
| `No hay interfaz` | Se cambió la conexión a otra interfaz sin cambiar la clave | Use Wi‑Fi en `menuconfig` (clave `WIFI_STA_DEF`) |

---

## Estructura

```
├── firmware/
│   └── wifi_info/
│       ├── CMakeLists.txt          EXTRA_COMPONENT_DIRS -> protocol_examples_common
│       ├── sdkconfig.defaults      esp32c6, Wi-Fi (SSID/clave en menuconfig)
│       ├── sdkconfig.qemu          Variante para QEMU (ESP32 + Ethernet emulada)
│       └── main/
│           ├── CMakeLists.txt
│           └── wifi_info.c         Conexion y lectura de IP, mascara y gateway
├── scripts/
│   ├── capturas.py                 Figuras del informe (Playwright)
│   ├── informe_a_docx.py           Genera el .docx a partir del .md (pandoc)
│   ├── referencia.docx             Plantilla de pandoc
│   └── diagramas/                  Fuente Mermaid del diagrama de secuencia
└── docs/
    ├── INFORME_TECNICO.md          El informe
    ├── Informe_tecnico_ESP32_Conexiones_WIFI.docx
    └── evidencias/                 Figuras, salida de build/size y monitor de QEMU
```

---

## Licencia

MIT (ver `LICENSE` en la raíz del repositorio).
