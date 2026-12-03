# Internet of Things

## Contenido

| Carpeta | Tema |
|---|---|
| [`Ejercicios de multitareas en un solo nucleo/`](<Ejercicios de multitareas en un solo nucleo>) | Planificación de tareas con FreeRTOS en el ESP32‑C6: prioridades, reparto por turnos, colas, inanición y watchdog |
| [`Pulsador con pull-down interno/`](<Pulsador con pull-down interno>) | Entrada y salida digital en el ESP32‑C6: pulsador y LED usando la resistencia pull-down interna del chip en lugar de una física |
| [`Potenciometro con salida PWM/`](<Potenciometro con salida PWM>) | Entrada analógica y salida PWM en el ESP32‑C6: un potenciómetro leído con el ADC de 12 bits regula el brillo de un LED |
| [`Monitoreo de variables en la nube con HTTP/`](<Monitoreo de variables en la nube con HTTP>) | HTTP con ESP‑IDF v6.1 en el ESP32‑C6: envía temperatura del chip, RSSI y memoria libre con `esp_http_client` a un servidor propio con la API de ThingSpeak y un tablero web; probado en simulación con el target `linux` de ESP‑IDF |
| [`Protocolo ligero para IoT MQTT/`](<Protocolo ligero para IoT MQTT>) | MQTT con ESP‑IDF v6.1 en el ESP32‑C6: publica la temperatura del chip y, como suscriptor, recibe comandos al instante para un LED, a través de un broker MQTT público con un tablero web (el firmware también sirve para ThingSpeak) |
| [`Zigbee Mesh/`](<Zigbee Mesh>) | Red Zigbee en malla con esp-zigbee-sdk v2 en el ESP32‑C6: coordinador, router y end device *sleepy* (*deep sleep*) que reportan temperatura y humedad; con dos placas, en dos fases |
| [`BLE bleprph control del LED interno/`](<BLE bleprph control del LED interno>) | Bluetooth LE con NimBLE (ejemplo `bleprph`) en el ESP32‑C6: el celular cambia el color del LED RGB WS2812 escribiendo un byte y recibe por *Notify* el estado del botón BOOT; incluye un simulador web |
| [`ESP32 Conexiones WIFI/`](<ESP32 Conexiones WIFI>) | Wi‑Fi en modo estación con ESP‑IDF: `example_connect()` con la red de `menuconfig` y lectura de IP, máscara de red y puerta de enlace con `esp_netif`; compilado para el ESP32‑C6 y ejecutado en el emulador QEMU |

## Licencia

MIT (ver `LICENSE`), salvo indicación distinta dentro de cada carpeta.
