# Monitoreo de variables en la nube mediante HTTP — ESP32‑C6

El ESP32‑C6 envía tres variables a la nube con **peticiones HTTP**, usando el cliente oficial
`esp_http_client` de **ESP‑IDF v6.1**. El código parte de la práctica *ESP32: Conexiones WIFI*:
`example_connect()` y la impresión de la IP.

- **La nube es un servidor propio.** No hay cuenta de ThingSpeak, así que `servidor/servidor.py`
  hace de nube con **la misma API**: `GET /update?api_key=…&field1=…` y `feeds.json`. Pasar a
  ThingSpeak es cambiar dos valores en `menuconfig`.
- **Se probó sin placa.** El firmware se compiló para el ESP32‑C6 (compila y cabe en la flash) y
  se ejecutó con el **target `linux` de ESP‑IDF**, en el contenedor oficial de Espressif: es el
  mismo `main.c` y el mismo `esp_http_client`, con las variables generadas en el PC.

> **[→ Leer el informe técnico](docs/INFORME_TECNICO.md)**
> · También en Word: [`docs/Informe_tecnico_HTTP_ESP32-C6.docx`](docs/Informe_tecnico_HTTP_ESP32-C6.docx)

| Carpeta | Qué hay |
|---|---|
| [`firmware/monitor_http/`](firmware/monitor_http) | Proyecto ESP‑IDF. Cada 20 s lee la **temperatura del chip** (mediana de 5 lecturas), el **RSSI** del Wi‑Fi y la **memoria libre**, y los envía con `GET /update` |
| [`servidor/`](servidor) | `servidor.py` (biblioteca estándar de Python): guarda las entradas, responde como ThingSpeak y sirve `tablero.html` con las gráficas. Incluye su prueba `test_servidor.py` |
| [`simulacion/`](simulacion) | `simular.ps1`: compila para la placa, corre 40 envíos simulados y los casos límite, y deja los registros en `docs/evidencias/` |
| [`docs/`](docs) | Informe (Markdown y Word) y evidencias |

![Quién envía, quién guarda y quién grafica](docs/evidencias/fig1_arquitectura.png)

**Resultados** (detalle en el informe):

- **Placa.** Compila para el ESP32‑C6: 1,06 MB, que no caben en la partición de 1 MB por defecto;
  en la de 1,5 MB queda 31 % libre.
- **40 de 40 envíos** aceptados cada 20 s en la simulación, sin huecos en las entradas.
- **Con 15 s se perdió la mitad.** Los envíos llegaban cada 14,99 s (la espera se redondea al
  *tick* de FreeRTOS) y el límite de 15 s, el mismo de ThingSpeak, rechazaba uno sí y uno no. Por
  eso el periodo es de 20 s.
- **Mediana.** Descartó los 5 saltos de +27,88 °C simulados; ninguno llegó a la nube.
- **Casos límite.** Envíos demasiado seguidos, clave incorrecta y servidor apagado: el firmware
  registró cada rechazo o error y siguió funcionando.
- **HTTP frente a MQTT.** 342 bytes por lectura (152 de petición y 190 de respuesta), frente a 72
  con MQTT.
- **Pendiente en la placa:** el Wi‑Fi, el RSSI real y el tiempo de cada envío. La simulación da
  tiempos en múltiplos de 100 ms que no son de la red.

## Variables que se envían

| Campo | Variable | En la placa | En la simulación |
|---|---|---|---|
| `field1` | Temperatura del chip (°C) | `temperature_sensor`, mediana de 5 | 29 ± 1,5 °C + ruido; 1 de cada 40 lecturas con el salto de +27,88 °C que se vio en la placa |
| `field2` | Señal Wi‑Fi, RSSI (dBm) | `esp_wifi_sta_get_ap_info()` | −58 ± 4 dBm |
| `field3` | Memoria libre (KiB) | `esp_get_free_heap_size()` | ~265 ± 3 KiB |

## Cómo usarlo con la placa

```powershell
# 1. Servidor en el PC (imprime la clave de escritura)
python servidor\servidor.py
# 2. Firmware (en la terminal de ESP-IDF)
cd firmware\monitor_http
idf.py set-target esp32c6
idf.py menuconfig      # Example Connection Configuration: Wi-Fi
                       # Monitoreo HTTP: URL del PC (http://<IP>:8080) y la clave
idf.py build flash monitor
# 3. Tablero: http://localhost:8080/
```

## Cómo repetir la simulación (sin placa)

Requiere Docker Desktop encendido y Python 3:

```powershell
.\simulacion\simular.ps1            # todo: placa, 40 envíos y casos límite (~25 min)
.\simulacion\simular.ps1 -Solo casos
```

El enunciado del profesor no se sube al repositorio, como en las prácticas anteriores.
