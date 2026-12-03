# BLE bleprph: control del LED interno — ESP32‑C6

Comunicación **Bluetooth Low Energy** bidireccional entre la **ESP32‑C6‑DevKitC‑1** y un celular
con **nRF Connect**, a partir del ejemplo `bleprph` (pila **NimBLE**) de **ESP‑IDF v6.0.2**:

- **Celular → placa (Write):** un byte escrito en la característica cambia el color del LED RGB
  WS2812 de la placa (GPIO 8), con el componente oficial `espressif/led_strip`.
- **Placa → celular (Notify):** al presionar o soltar el botón **BOOT** (GPIO 9) la placa envía
  `0x01` o `0x00`.

> **[→ Leer el informe técnico](docs/INFORME_TECNICO.md)**
> · También en Word: [`docs/Informe_tecnico_BLE_bleprph_ESP32-C6.docx`](docs/Informe_tecnico_BLE_bleprph_ESP32-C6.docx)

| Carpeta | Qué contiene |
|---|---|
| [`firmware/bleprph/`](firmware/bleprph) | Proyecto ESP‑IDF: el ejemplo `bleprph` con el LED, el botón y las notificaciones |
| [`simulacion/index.html`](simulacion/index.html) | Simulador web de la práctica: placa, app BLE y monitor serie. Se abre directo en el navegador |
| [`scripts/capturas.py`](scripts/capturas.py) | Genera las figuras del informe (salida de compilación y capturas del simulador) |
| [`docs/`](docs) | Informe técnico (Markdown y Word) y evidencias |

![Simulación: Notify activo y BOOT presionado](docs/evidencias/fig10_sim_boot_presionado.png)

**Estado:**

- El firmware **compila** con ESP‑IDF v6.0.2 para `esp32c6` **sin advertencias**: `bleprph.bin`
  ocupa 680,944 B y deja libre el 35 % de la partición de 1 MB. La salida está en
  [`docs/evidencias/`](docs/evidencias).
- **Todavía no se probó en placa**, así que no hay fotos ni registro real del monitor serie. Las
  figuras del informe son capturas del **simulador** y están marcadas así.

El enunciado del profesor no se sube al repositorio, igual que en las prácticas anteriores.

---

## Cómo ponerlo en marcha

### 1. ESP‑IDF v6.0.2

En cada terminal nueva (PowerShell):

```powershell
. C:\esp\v6.0.2\esp-idf\export.ps1
```

Para instalarlo en otro equipo (Git y Python 3.10 o posterior):

```powershell
git clone -b v6.0.2 --depth 1 --recursive --shallow-submodules https://github.com/espressif/esp-idf.git C:\esp\v6.0.2\esp-idf
C:\esp\v6.0.2\esp-idf\install.ps1 esp32c6
```

`espressif/led_strip` se descarga solo la primera vez que se compila (`main/idf_component.yml`).

### 2. Compilar y grabar

```powershell
cd firmware\bleprph
idf.py build                  # el target esp32c6 ya viene en sdkconfig.defaults
idf.py -p COMx flash monitor
```

Para salir del monitor: `Ctrl + ]`.

### 3. Probar con nRF Connect

1. Escanear y conectarse a **`nimble-bleprph`**.
2. Abrir **Unknown Service** `59462f12-9543-9999-12c8-58b459a2712d`.
3. En la característica `33333333-2222-2222-1111-111100000000` (READ, WRITE, NOTIFY, INDICATE):
   - **Flecha arriba (Write)**, tipo **BYTE / HEX**:

     | Valor | LED |
     |---|---|
     | `01` | Azul |
     | `02` | Verde |
     | `03` | Rojo |
     | `00` | Apagado |

   - **Tres flechas abajo (Notify)**: activar y presionar BOOT. Llega `0x01` al presionar y `0x00`
     al soltar.

En el monitor serie aparece `LED: Comando recibido: 0x..` en cada escritura y
`BOTON: BOOT presionado -> notificando 0x01` en cada cambio del botón.

### 4. Simulador

Abra `simulacion/index.html` en el navegador: **Conectar USB** → **Escanear** → **Conectar**, envíe
`01`/`02`/`03`/`00` y, con **Notify** activo, mantenga presionado **BOOT** en la placa dibujada.

### 5. Regenerar las figuras y el informe en Word

```powershell
pip install playwright
python scripts\capturas.py          # figuras en docs/evidencias (usa el Chrome instalado)
python scripts\informe_a_docx.py    # docs/Informe_tecnico_BLE_bleprph_ESP32-C6.docx
```

`informe_a_docx.py` usa pandoc (`winget install JohnMacFarlane.Pandoc`). Al abrir el `.docx`,
actualice el índice en Word (clic derecho → Actualizar campo).

---

## Cambios respecto a la guía

La guía está escrita para una versión anterior de `bleprph`. En ESP‑IDF v6.0.2:

| La guía dice | En v6.0.2 | Qué se hizo |
|---|---|---|
| Agregar `.val_handle` y `NOTIFY` a la característica | Ya tiene `.val_handle = &gatt_svr_chr_val_handle` y `NOTIFY` | `enviar_estado_boton()` usa `gatt_svr_chr_val_handle` |
| El dato se copia en `gatt_svr_sec_test_static_val` | Se copia en `gatt_svr_chr_val` | Se pasa `gatt_svr_chr_val` a `controlar_led_rgb()` |
| Llamar siempre al LED | `gatt_svr_write()` puede fallar por longitud | Se llama solo si `rc == 0` |

Tras cada escritura el ejemplo llama a `ble_gatts_chr_updated()`, así que un celular suscrito
recibe como eco el valor que escribió.

---

## Estructura

```
├── firmware/
│   └── bleprph/                    Proyecto ESP-IDF (ejemplo bleprph de ESP-IDF v6.0.2)
│       ├── CMakeLists.txt
│       ├── sdkconfig.defaults      NimBLE + target esp32c6
│       ├── sdkconfig.defaults.esp32c6
│       └── main/
│           ├── main.c              LED RGB, tarea del boton BOOT, conn_handle_actual
│           ├── gatt_svr.c          Servicio GATT: Write -> LED, enviar_estado_boton() -> Notify
│           ├── bleprph.h, Kconfig.projbuild, CMakeLists.txt
│           └── idf_component.yml   espressif/led_strip ^3.0.0
├── simulacion/
│   └── index.html                  Simulador web de la practica
├── scripts/
│   ├── capturas.py                 Figuras del informe (Playwright)
│   ├── informe_a_docx.py           Genera el .docx a partir del .md (pandoc)
│   └── referencia.docx             Plantilla de pandoc
└── docs/
    ├── INFORME_TECNICO.md          El informe
    ├── Informe_tecnico_BLE_bleprph_ESP32-C6.docx
    └── evidencias/                 Figuras y salida de idf.py build / size
```

---

## Licencia

MIT (ver `LICENSE` en la raíz del repositorio), salvo `firmware/bleprph`: parte del ejemplo
`bleprph` de [ESP‑IDF](https://github.com/espressif/esp-idf), cuyos archivos fuente son
Apache 2.0 y conservan su cabecera original; los cambios de la práctica se publican bajo la misma
licencia.
