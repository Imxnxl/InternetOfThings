# Zigbee Mesh — ESP32‑C6

Red **Zigbee en malla** con los tres roles nativos del estándar: **Coordinador (ZC)**, **Router
(ZR)** y **End Device (ZED)** *sleepy*. Los nodos sensores reportan temperatura y humedad al
coordinador. Está hecha con el SDK oficial **esp-zigbee-sdk v2.0.5** (API `ezb_*`; la API v1
`esp_zb_*` de casi todos los tutoriales no compila con él) sobre **ESP‑IDF v6.1**, usando el radio
IEEE 802.15.4 que trae integrado el ESP32‑C6.

> **[→ Leer el informe técnico](docs/INFORME_TECNICO.md)**
> · También en Word: [`docs/Informe_tecnico_Zigbee_Mesh_ESP32-C6.docx`](docs/Informe_tecnico_Zigbee_Mesh_ESP32-C6.docx)

| Programa | Papel | Qué hace |
|---|---|---|
| [`firmware/coordinator/`](firmware/coordinator) | Coordinador (ZC) | Forma la red, la deja abierta 180 s y recibe los reportes. Deduce el rol de cada nodo por su *Device Announce* e imprime una línea `DATA {...}` por lectura. **BOOT** reabre la red e imprime la tabla de vecinos |
| [`firmware/router/`](firmware/router) | Router (ZR) | Se une a la red y reporta cada 10 s al coordinador (`0x0000`). Tiene el radio siempre encendido y acepta hijos. **BOOT** fuerza un reporte y abre la red |
| [`firmware/end_device/`](firmware/end_device) | End Device *sleepy* (ZED) | Despierta, lee el sensor, envía los dos reportes y vuelve a *deep sleep* 30 s |
| [`firmware/th_sensor/`](firmware/th_sensor) | Componente compartido | Sensor interno del chip con humedad **simulada** (por defecto), DHT11 o DHT22, a elegir en `menuconfig` |
| [`scripts/serial_monitor.py`](scripts/serial_monitor.py) | Evidencia | Guarda en CSV las líneas `DATA` del coordinador |

![Topología con cuatro placas](docs/evidencias/fig2_topologia_4_placas.png)

**Estado:**

- Los tres programas **compilan** con ESP‑IDF v6.1 para `esp32c6` sin advertencias. Los tamaños
  están en la tabla de abajo y la salida completa en [`docs/evidencias/`](docs/evidencias).
- **No se probó en placa** (no hubo presentación física), así que no hay registros del monitor
  serie. El informe describe la salida esperada y la marca como tal.
- Solo hay **dos placas**. Por eso la red se prueba en dos fases: primero ZC + ZR, y luego ZC + ZED
  con la misma placa B. Así **no se puede demostrar el salto multi‑hop** ZED → ZR → ZC. El mismo
  firmware sirve sin cambios para 4 placas (1 ZC + 1 ZR + 2 ZED).

| Programa | Binario | Libre en la partición de 940 KB |
|---|---|---|
| Coordinador | 519,296 B | 46 % |
| Router | 522,064 B | 46 % |
| End device | 506,768 B | 47 % |
| Router con DHT11 (compilación de prueba del driver) | 519,760 B | 46 % |

El enunciado del profesor no se sube al repositorio, igual que en las prácticas anteriores.

---

## Cómo ponerlo en marcha

### 1. ESP‑IDF v6.1

En este equipo ya está instalado en `C:\esp\v6.1\esp-idf`. En cada terminal nueva (PowerShell):

```powershell
. C:\esp\v6.1\esp-idf\export.ps1
```

Para instalarlo en otro equipo (Git y Python 3.10 o posterior):

```powershell
git clone -b v6.1 --depth 1 --recursive --shallow-submodules https://github.com/espressif/esp-idf.git C:\esp\v6.1\esp-idf
C:\esp\v6.1\esp-idf\install.ps1 esp32c6
```

El SDK recomienda ESP‑IDF v5.5.4, pero su integración continua también compila contra v6.1, que
es con la que se hizo la práctica. La biblioteca `espressif/esp-zigbee-lib` 2.0.5 se descarga sola
la primera vez que se compila cada programa (`main/idf_component.yml`).

### 2. Compilar y grabar

Placa conectada por el USB‑C **CH343** (COM5 en este equipo):

```powershell
cd firmware\coordinator            # o firmware\router / firmware\end_device
idf.py build                       # el target esp32c6 ya viene en sdkconfig.defaults
idf.py -p COM5 erase-flash         # SIEMPRE que la placa cambie de rol
idf.py -p COM5 flash monitor
```

Para salir del monitor: `Ctrl + ]`. El `erase-flash` hace falta al cambiar de rol porque la NVS
guarda la red y el tipo de dispositivo del programa anterior.

### 3. Prueba con dos placas

| Placa | Fase 1 | Fase 2 |
|---|---|---|
| A (conectada a la PC) | Coordinador | Coordinador |
| B | Router con sensor (USB) | Se borra y se graba como End Device *sleepy* |

**Fase 1.** Grabe el coordinador en la placa A y el router en la placa B, cada una con
`erase-flash`, en los primeros 180 s después de que el coordinador forme la red. En el monitor del
coordinador debe aparecer el *Device Announce* del router (`FFD (router)`, `rx_on_when_idle=1`) y,
cada 10 s, sus dos reportes y una línea `DATA {..."role":"ZR"...}`. Si la red ya se cerró, pulse
**BOOT** en el coordinador.

**Fase 2.** Borre la placa B (`idf.py -p COMx erase-flash`) y grábele el end device. Pulse
**BOOT** en el coordinador si la red está cerrada. El ZED se une, reporta, duerme 30 s y repite;
en el coordinador aparece como `RFD (end device)`, `rx_on_when_idle=0` y `"role":"ZED"`.

### 4. Conexiones en la nanoESP32‑C6

| Qué | Pin de la placa | Nota |
|---|---|---|
| Despertar el ZED con un botón | **GPIO7** (conector izquierdo J1, posición 9) → botón → GND | El BOOT (GPIO9) no sirve: en el C6 solo los LP GPIO 0–7 despiertan de *deep sleep* |
| DHT11 / DHT22 (opcional) | Datos en **GPIO2** (conector derecho J6, posición 14), VCC a 3V3, GND | La línea de datos necesita un pull‑up de 4.7–10 kΩ (casi todos los módulos lo traen) |

Sin DHT no hay que conectar nada: el modo por defecto usa el sensor interno del chip, que marca la
temperatura del silicio (más alta que la del ambiente), y una humedad simulada de 40–50 %.

### 5. Opciones (`idf.py menuconfig`)

| Menú | Opción | Por defecto |
|---|---|---|
| Zigbee Mesh - Red | Canal primario / máscara de canales secundarios | 13 / todos (11–26) |
| Zigbee Mesh - Red | *Endpoint* del coordinador (igual en los 3 programas) | 1 |
| Sensor de temperatura y humedad | Interno + humedad simulada, DHT11 o DHT22 / GPIO del DHT | Interno / 2 |
| Zigbee Mesh - Router | Periodo de reporte | 10 s |
| Zigbee Mesh - End Device | Periodo de *deep sleep* | 30 s |
| ESP Zigbee DevKit GPIO Configuration | GPIO de despertar del ZED | 7 |

### 6. Guardar la evidencia

Con el coordinador conectado (y `idf.py monitor` cerrado):

```powershell
python scripts\serial_monitor.py --port COM5 --csv datos_zigbee.csv
python scripts\serial_monitor.py --file monitor.log --csv datos_zigbee.csv   # desde un log guardado
python scripts\serial_monitor.py --selftest
```

El CSV tiene las columnas `host_time, src, role, temp, hum, rssi`.

### 7. Regenerar el informe en Word

```powershell
python scripts\informe_a_docx.py
```

Usa pandoc (`winget install JohnMacFarlane.Pandoc`). Las figuras se generan a partir de
`scripts/diagramas/*.mmd` con `npx -y @mermaid-js/mermaid-cli@11.17.0 -i <fig>.mmd -o
docs/evidencias/<fig>.png -b white -s 2 -w 1100`. Al abrir el `.docx`, actualice el índice en
Word (clic derecho → Actualizar campo).

---

## Problemas previstos

No se observaron en placa: salen de cómo funciona el firmware y sirven para empezar a revisar.

| Lo que aparece | Causa | Solución |
|---|---|---|
| `No se pudo unir a la red (estado ...), reintentando` en el router o el ZED | La red del coordinador ya se cerró (abre 180 s) | Pulse **BOOT** en el coordinador |
| La placa B sigue comportándose con el rol anterior | La NVS conserva la red y el tipo de dispositivo | `idf.py -p COM5 erase-flash` y grabar de nuevo |
| `"role":"?"` en las líneas `DATA` | El coordinador se reinició y perdió los anuncios; el nodo no es su vecino directo | Reinicie el nodo para que vuelva a anunciarse |
| `Lectura del DHT fallida (...)` | Una interrupción deformó un pulso o falta el pull‑up | Se reintenta solo hasta 3 veces; si persiste, revise el pull‑up y el GPIO |
| El ZED no despierta al pulsar BOOT | GPIO9 no puede despertar al C6 | Use GPIO7 a GND |
| `W spi_flash: Detected size(...) larger than the size in the binary image header(2048k)` | La placa tiene más flash que los 2 MB configurados | Solo es un aviso |

---

## Estructura

```
├── firmware/
│   ├── coordinator/                Proyecto ESP-IDF del coordinador (ZC)
│   │   ├── CMakeLists.txt          Agrega los componentes compartidos (EXTRA_COMPONENT_DIRS)
│   │   ├── sdkconfig.defaults      Target, particiones y biblioteca ZC/ZR
│   │   ├── partitions.csv          Particiones del SDK (incluye zb_fct)
│   │   ├── dependencies.lock       Version exacta de espressif/esp-zigbee-lib
│   │   └── main/                   coordinator.c, coordinator.h, idf_component.yml
│   ├── router/                     Router (ZR), misma estructura + Kconfig.projbuild (periodo)
│   ├── end_device/                 End device sleepy (ZED) + Kconfig.projbuild (deep sleep)
│   ├── th_sensor/                  Componente: DHT11 / DHT22 / interno + humedad simulada
│   ├── alarm_timer/                Componente: reintentos + Kconfig de red (canal, endpoint del ZC)
│   ├── switch_driver/              Componente: boton BOOT (del SDK)
│   └── sdkconfig.mbedtls_minimal   mbedTLS reducido a lo que usa Zigbee (del SDK)
├── scripts/
│   ├── serial_monitor.py           Lineas DATA del coordinador -> CSV
│   ├── informe_a_docx.py           Genera el .docx a partir del .md (pandoc)
│   ├── referencia.docx             Plantilla de pandoc (indice en pagina nueva)
│   └── diagramas/                  Fuentes Mermaid de las figuras
└── docs/
    ├── INFORME_TECNICO.md          El informe
    ├── Informe_tecnico_Zigbee_Mesh_ESP32-C6.docx   El mismo informe en Word
    └── evidencias/                 Figuras y salida de idf.py size de cada programa
```

---

## Licencia

MIT (ver `LICENSE` en la raíz del repositorio). `alarm_timer`, `switch_driver`,
`sdkconfig.mbedtls_minimal`, las tablas de particiones y la estructura de cada programa vienen de
los ejemplos de [esp-zigbee-sdk](https://github.com/espressif/esp-zigbee-sdk), que son de dominio
público (CC0); cada archivo conserva su cabecera original.
