# Informe técnico

## Monitoreo de variables en la nube mediante el protocolo HTTP y ESP‑IDF

**Alumno:** Josue Imanol Saavedra Mandujano · Internet de las Cosas (SE3A) · ITSUR · diciembre de 2026

**Práctica:** a partir del código de la práctica *ESP32: Conexiones WIFI*, enviar a la nube por HTTP variables que mide el ESP32‑C6, con el SDK oficial ESP‑IDF y su cliente `esp_http_client`. Entregables: código fuente en GitHub e informe técnico con resultados y conclusiones.

**Código y datos:** ver el `README.md` de esta carpeta, en el repositorio [github.com/Imxnxl/InternetOfThings](https://github.com/Imxnxl/InternetOfThings).

**Alcance de las pruebas:** no hubo cuenta de ThingSpeak ni placa disponible para esta entrega. La nube es un servidor propio con la API de ThingSpeak (sección 4.3), y el firmware se compiló para el ESP32‑C6 pero se **ejecutó en simulación** con el target `linux` de ESP‑IDF (sección 4.5). La sección 6 separa lo que la simulación demuestra de lo que solo se puede medir en la placa.

---

## 1. Objetivo

- Conectar el ESP32‑C6 a la red Wi‑Fi con el código base de la práctica anterior y enviar periódicamente a un servicio en la nube tres variables: la temperatura del chip, la intensidad de la señal Wi‑Fi (RSSI) y la memoria libre.
- Usar HTTP con el cliente oficial de ESP‑IDF y la API de escritura de ThingSpeak (`/update`), de modo que el mismo firmware sirva para ThingSpeak o para un servidor propio.
- Visualizar las variables en un tablero web y comprobar cómo se comporta el sistema cuando la clave es incorrecta, cuando los envíos llegan demasiado seguidos y cuando no hay servidor.

---

## 2. Fundamento

### 2.1 HTTP: petición y respuesta

HTTP es un protocolo **cliente‑servidor síncrono**: el cliente abre una conexión TCP, envía una **petición** (método, ruta, cabeceras y, opcionalmente, un cuerpo) y espera la **respuesta** (código de estado, cabeceras y cuerpo). En IoT, el dispositivo es el cliente y la plataforma en la nube es el servidor. A diferencia de MQTT, no hay un intermediario que reparta mensajes: cada dato es una petición independiente, y el dispositivo sabe en el momento si el servidor lo aceptó.

| | GET | POST |
|---|---|---|
| Dónde van los datos | En la URL: `/update?field1=29.4` | En el cuerpo de la petición |
| Uso típico | Consultar; escrituras sencillas como la de ThingSpeak | Enviar datos o formularios |
| En esta práctica | El firmware escribe con `GET /update` | El servidor también acepta `POST /update` |

### 2.2 La API de escritura de ThingSpeak

ThingSpeak organiza los datos en **canales** con hasta ocho campos (`field1`…`field8`). Para escribir, el dispositivo pide:

```
GET /update?api_key=<WRITE_API_KEY>&field1=29.42&field2=-58&field3=265 HTTP/1.1
Host: api.thingspeak.com
```

La respuesta es texto plano con el **número de la entrada** que se guardó (1, 2, 3…), o `0` si se rechazó. Con una cuenta gratuita, el canal acepta un dato cada **15 s**; lo que llega antes se responde con `0`. Para leer, `GET /channels/<ID>/feeds.json?results=N` devuelve las últimas N entradas en JSON.

### 2.3 HTTP frente a MQTT

La práctica anterior hizo lo mismo con MQTT. Las diferencias que importan para un sensor:

| | HTTP (esta práctica) | MQTT (práctica anterior) |
|---|---|---|
| Modelo | Cliente‑servidor, petición‑respuesta | Publicador‑suscriptor con broker |
| Conexión | Se abre y se cierra en cada envío | Una conexión TCP abierta (keep‑alive) |
| Confirmación | Inmediata: código HTTP y número de entrada | Con QoS 0, ninguna |
| Cabeceras | Texto, cientos de bytes | Binarias, desde 2 bytes |
| Recibir órdenes | El dispositivo tiene que preguntar (sondeo) | El broker se las envía al instante |

### 2.4 Las variables

- **Temperatura del chip.** El ESP32‑C6 tiene un sensor de temperatura integrado (driver `temperature_sensor`). Mide el silicio, no el aire. En la práctica de MQTT marcó entre 26,8 y 31,8 °C y una vez dio un salto de +27,88 °C; por eso cada muestra es la **mediana de 5 lecturas**.
- **RSSI** (*Received Signal Strength Indicator*). Potencia con que llega la señal del punto de acceso, en dBm: −50 dBm es una señal muy buena; por debajo de −80 dBm la conexión se vuelve inestable.
- **Memoria libre.** RAM disponible (`esp_get_free_heap_size()`). Si baja en cada envío, el programa tiene una fuga de memoria; por eso conviene vigilarla.

---

## 3. Materiales

| Elemento | Uso |
|---|---|
| ESP32‑C6 DevKit (destino del firmware) | Compilación para el chip y tamaño del programa |
| ESP‑IDF v6.1, imagen Docker oficial `espressif/idf:v6.1` | Compilar para `esp32c6` y para `linux`, y ejecutar la simulación |
| Docker Desktop (Windows 11) | Contenedor de la simulación |
| Python 3.13 (solo biblioteca estándar) | `servidor.py`: la nube de la práctica |
| Navegador | `tablero.html` |
| Python + matplotlib, Node + `docx` | Figuras y versión Word de este informe |

---

## 4. Desarrollo

### 4.1 Punto de partida: la práctica de Wi‑Fi

La práctica *ESP32: Conexiones WIFI* pide crear un proyecto, agregar en el `CMakeLists.txt` raíz la línea

```cmake
set(EXTRA_COMPONENT_DIRS $ENV{IDF_PATH}/examples/common_components/protocol_examples_common)
```

y conectar con `example_connect()` para después imprimir la IP. Esta práctica conserva las dos cosas: el `CMakeLists.txt` del proyecto tiene esa línea, y `app_main()` inicializa NVS, la pila de red y el bucle de eventos, llama a `example_connect()` (SSID y contraseña en `menuconfig`) e imprime la IP con el mismo código (`plataforma_mostrar_ip()`).

### 4.2 Firmware

Después de conectarse, una tarea repite cada 20 s (sección 5.2):

1. **Lee las variables.** Cinco lecturas del sensor de temperatura, ordenadas, y se queda con la mediana; avisa si alguna se aleja más de 5 °C. Luego el RSSI y la memoria libre.
2. **Arma la URL** con la API de ThingSpeak: `"%s/update?api_key=%s&field1=%.2f&field2=%d&field3=%u"`.
3. **Envía** con `esp_http_client`: `init` → `open` → `fetch_headers` → `read_response` → `close` → `cleanup`. Es el patrón de `http_native_request()` del ejemplo oficial de ESP‑IDF.
4. **Interpreta la respuesta.** Un número mayor que 0 es la entrada guardada; `0` es un rechazo (clave o ritmo); sin respuesta, registra el error y lo intenta de nuevo en el siguiente periodo, sin detener el programa.

El periodo se cuenta desde el inicio de cada ciclo, así que el tiempo de leer y enviar no se acumula. La URL del servidor, la clave, el periodo y el número de envíos están en `menuconfig → Monitoreo HTTP` (`Kconfig.projbuild`), no en el código.

### 4.3 Por qué un servidor propio y no ThingSpeak

Igual que en la práctica de MQTT, no fue posible crear la cuenta de MathWorks que exige ThingSpeak. En lugar de cambiar el firmware, `servidor/servidor.py` imita la parte de ThingSpeak que usa la práctica:

| Ruta | Respuesta |
|---|---|
| `GET` o `POST /update?api_key=…&field1=…` | `200` y el número de entrada; `400` y `0` con otra clave; `200` y `0` si llega antes de 15 s o un campo no es número |
| `GET /channels/1/feeds.json?results=N` | Las últimas N entradas, con el mismo JSON que ThingSpeak |
| `GET /channels/1/feeds/last.json` | La última entrada |
| `GET /` | El tablero web |

Usa solo la biblioteca estándar de Python (`http.server`), guarda cada entrada en `canal.csv` y anota cada petición en `peticiones.log` con los bytes recibidos y enviados, **sin la clave**. Para pasar a ThingSpeak basta poner en `menuconfig` la URL `http://api.thingspeak.com` y la Write API Key del canal. Su prueba automática (`test_servidor.py`) comprueba las respuestas de la tabla.

### 4.4 Tablero web

`tablero.html` lo sirve el mismo servidor. Cada 5 s pide `feeds.json?results=120` y dibuja una gráfica por variable, el último valor y una tabla con las ocho entradas más recientes. No depende de bibliotecas externas.

### 4.5 Simulación con el target `linux` de ESP‑IDF

ESP‑IDF puede compilar un proyecto para el target `linux`: el programa corre como un proceso del PC, con FreeRTOS, `ESP_LOG` y `esp_http_client` reales, pero con los sockets del sistema en lugar del Wi‑Fi. El ejemplo oficial `esp_http_client` de ESP‑IDF v6.1 lo admite. Así se separó lo que depende del chip:

| | Placa (`esp32c6`) | Simulación (`linux`) |
|---|---|---|
| `main.c` y `esp_http_client` | Igual | Igual |
| Wi‑Fi | `example_connect()` | `esp_stubs` del ejemplo oficial: el PC ya está conectado |
| Variables | `plataforma_esp32c6.c`: sensor, RSSI y memoria reales | `plataforma_simulada.c`: valores generados |
| Tiempo | `esp_timer_get_time()` | `clock_gettime()` |

`main/CMakeLists.txt` elige el archivo de plataforma según el target. Los valores simulados imitan lo medido en la placa en la práctica de MQTT: temperatura de 29 ± 1,5 °C con ruido y, en una de cada 40 lecturas, el salto de +27,88 °C, para comprobar que la mediana lo descarta.

`simulacion/simular.ps1` hace todo: compila para `esp32c6`; arranca `servidor.py` en Windows; compila para `linux` y ejecuta el firmware en el contenedor `espressif/idf:v6.1`, que llega al servidor como `host.docker.internal:8080`; y guarda los registros en `docs/evidencias/`.

![Figura 1. Quién envía, quién guarda y quién grafica. El mismo main.c se ejecuta en la placa o, en esta entrega, en el contenedor de ESP-IDF con el target linux](evidencias/fig1_arquitectura.png)

---

## 5. Pruebas y resultados

### 5.1 Compilación para el ESP32‑C6

El firmware compila para `esp32c6` sin advertencias propias (`docs/evidencias/esp32c6_compilacion.txt`):

| Dato | Valor |
|---|---|
| Tamaño del programa (`monitor_http.bin`) | 1 061 968 bytes (0x103450) |
| Partición de la aplicación | 1 500 KiB (`CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE`) — queda 31 % libre |
| RAM usada al arrancar (DIRAM) | 140 191 bytes de 452 112 (31 %) |

Con Wi‑Fi y el cliente HTTP el programa pasa de 1 MB, así que **no cabe en la partición de 1 MB que trae ESP‑IDF por defecto**. Es lo mismo que ocurrió con MQTT, y se resolvió igual: `sdkconfig.defaults.esp32c6` elige la tabla de 1,5 MB.

### 5.2 Primer intento: un envío cada 15 s

La primera corrida usó un periodo de 15 s, el mínimo que acepta ThingSpeak gratuito. **De 40 envíos, el servidor rechazó exactamente la mitad**, alternando uno sí y uno no (`periodo15s_*`):

| | Valor |
|---|---|
| Envíos | 40: 20 aceptados, 20 respondidos con `0` |
| Intervalo entre peticiones, medido en el servidor | 14,988 – 14,999 s (media 14,990 s) |

La causa está en el firmware. `vTaskDelay(pdMS_TO_TICKS(espera))` redondea la espera hacia abajo al *tick* de FreeRTOS (10 ms), así que cada ciclo dura 10 ms menos que 15 s. Un envío que llega a los 14,99 s se rechaza. El siguiente llega a los 29,98 s de la última entrada aceptada y entra. **Con ThingSpeak pasaría exactamente lo mismo**, y sin aviso visible si el programa no revisa la respuesta. Por eso el periodo por defecto quedó en **20 s**, el mismo margen que usó la práctica de MQTT.

### 5.3 Monitoreo: 40 envíos cada 20 s

Con 20 s, la segunda corrida duró 13 minutos (`simulacion_*`):

| | Valor |
|---|---|
| Envíos | **40 de 40 aceptados**, entradas 1 a 40 sin huecos |
| Intervalo entre peticiones (servidor) | 19,986 – 20,000 s (media 19,990 s) |
| Temperatura recibida | 27,49 – 30,62 °C (media 29,19 °C) |
| RSSI | −62 a −55 dBm |
| Memoria libre | 262 – 268 KiB, sin tendencia a bajar |
| Lecturas anómalas descartadas | 5 (envíos 8, 16, 24, 32 y 40): 56,03 – 57,39 °C frente a medianas de 28,25 – 29,83 °C |

![Figura 2. Las tres variables tal como las guardó el servidor. Las líneas punteadas marcan los envíos en que una de las cinco lecturas tuvo el salto de +27,88 °C: la mediana lo descartó y no llegó a la nube](evidencias/fig2_variables.png)

Ninguna de las cinco lecturas anómalas llegó al servidor: la temperatura guardada nunca pasó de 30,62 °C. Un fragmento del registro del firmware (`simulacion_consola.txt`):

```
I (1763904) MONITOR_HTTP: Envio 1: T=29.23 C  RSSI=-55 dBm  RAM=266 KiB -> HTTP 200, entrada 1 (201 ms)
W (1903653) MONITOR_HTTP: Lectura anomala descartada: 57.39 C (mediana 29.52 C)
I (2543544) MONITOR_HTTP: Fin: 40 aceptados, 0 rechazados, 0 sin respuesta
```

### 5.4 Tablero web

![Figura 3. Tablero web durante la corrida de 20 s, con 30 entradas recibidas](evidencias/tablero_simulacion.png)

El tablero mostró las tres variables y la tabla de entradas, y se actualizó solo cada 5 s mientras llegaban los envíos. La onda de la temperatura es la de la simulación (periodo de 5 min).

### 5.5 Casos límite

El mismo firmware, configurado con 6 envíos cada 5 s (`simulacion/casos_limite.defaults`), contra tres servidores:

| Caso | Respuesta del servidor | Qué hizo el firmware |
|---|---|---|
| Envíos cada 5 s; el servidor exige 15 s | `200` y `1`, luego `0`, `0`, `0`, `2`, `0` | Registró 2 aceptados y 4 rechazados, y siguió |
| El servidor tiene otra clave | `400` y `0` en los 6 | Los registró como rechazados |
| No hay servidor | Ninguna: `Connection refused` | `ESP_ERR_HTTP_CONNECT`; lo intentó de nuevo en cada periodo, sin reiniciarse |

En el primer caso, el quinto envío entró porque llegó 19,9 s después del primero aceptado. Con HTTP, cada rechazo se conoce en el momento por la respuesta. Con MQTT y QoS 0, en cambio, la práctica anterior perdió mensajes sin que el publicador se enterara.

### 5.6 Bytes por lectura: HTTP frente a MQTT

El servidor anota los bytes de cada petición y de cada respuesta. Una lectura con las tres variables costó **152 bytes de petición** (la línea `GET /update?…` ocupa 82; las cabeceras de `esp_http_client`, el resto) y **190 de respuesta**, en total **342 bytes**.

![Figura 4. Bytes de aplicación por lectura. HTTP a ThingSpeak se midió con curl en la práctica de MQTT; su respuesta trae muchas más cabeceras que la del servidor propio](evidencias/fig3_bytes.png)

Para una lectura, HTTP gasta **4,8 veces** lo que MQTT con el servidor propio y **8,7 veces** con ThingSpeak, cuyas respuestas traen cabeceras de caché, CORS y seguimiento. Además, HTTP abre y cierra una conexión TCP en cada envío, con su saludo de tres paquetes; MQTT la mantiene abierta.

### 5.7 Lo que la simulación no mide: el tiempo de cada envío

El firmware registró de 200 a 202 ms por envío, y 100 ms cuando no había servidor: siempre múltiplos casi exactos de 100 ms. Desde el mismo contenedor, `curl` hizo la misma petición en 2,5 – 4 ms, y resolver `host.docker.internal` tomó menos de 7 ms. La diferencia viene del puerto de FreeRTOS para Linux y de cómo `esp-tls` espera el socket dentro de él, no de la red. Por eso **estos tiempos no se reportan como latencia**; en la placa habría que medirlos con el mismo registro.

---

## 6. Análisis

**Qué demuestra la simulación.** Ejecutó el código real: `main.c`, `esp_http_client`, `esp-tls`, FreeRTOS y `ESP_LOG`. Con eso quedan probados el armado de la URL, el envío, la lectura de la respuesta, la mediana que descarta lecturas anómalas, el manejo de errores y la temporización de los envíos. El fallo del periodo de 15 s es un ejemplo: viene de `pdMS_TO_TICKS`, que también existe en la placa. Además, el firmware compila para el ESP32‑C6 y cabe en la flash.

**Qué falta medir en la placa.** La conexión al Wi‑Fi (`example_connect()`), el RSSI y la memoria reales, y el tiempo de cada envío por Wi‑Fi. Los valores simulados imitan los que dio la placa en la práctica de MQTT, pero no los sustituyen.

**HTTP para monitorear.** HTTP resultó adecuado para enviar datos cada 20 s: es simple, cualquier servidor o navegador lo entiende, y cada envío se confirma con su respuesta. El costo es el tamaño (342 B frente a 72 B) y una conexión por envío. Para lecturas cada pocos segundos o para dispositivos con batería, MQTT es mejor. HTTP tampoco permite que la nube le avise al dispositivo: para recibir órdenes tendría que preguntar periódicamente.

**El límite de 15 s.** Un periodo igual al límite del servidor no deja margen: basta que un envío se adelante unos milisegundos para perderlo. El periodo debe ser **mayor** que el límite, y el programa debe revisar la respuesta. Si el firmware hubiera ignorado el `0`, la mitad de los datos se habría perdido sin aviso.

---

## 7. Conclusiones

- El ESP32‑C6 puede enviar variables a la nube con `esp_http_client` de ESP‑IDF v6.1 usando la API de ThingSpeak. El código de la práctica de Wi‑Fi se reutilizó sin cambios, y el firmware compila para la placa (1,06 MB, en una partición de 1,5 MB).
- Un servidor propio con la misma API sustituyó a ThingSpeak sin tocar el firmware. Pasar a ThingSpeak es cambiar la URL y la clave en `menuconfig`.
- En la simulación, **40 de 40 envíos** llegaron con un periodo de 20 s. Con 15 s se perdió **la mitad**, porque el redondeo al *tick* de FreeRTOS adelanta cada envío 10 ms y el límite del servidor lo rechaza. El periodo debe superar al límite.
- La mediana de 5 lecturas descartó los 5 saltos de +27,88 °C simulados; ninguno llegó a la nube.
- Cada lectura costó 342 bytes por HTTP, 4,8 veces más que por MQTT (72 B). A cambio, HTTP confirma cada envío: los rechazos por clave o por ritmo, y la falta de servidor, quedaron registrados en el firmware.
- El target `linux` de ESP‑IDF permitió probar el firmware completo sin placa. Lo que depende del radio, como el Wi‑Fi, el RSSI real y la latencia, queda pendiente de medirse en el ESP32‑C6.

---

## 8. Reproducibilidad

```powershell
# Simulación completa (Docker Desktop encendido; desde la carpeta de la práctica)
.\simulacion\simular.ps1               # placa + 40 envíos + casos límite (~25 min)
.\simulacion\simular.ps1 -Solo casos   # solo los casos límite

# Prueba del servidor
cd servidor; python -m unittest test_servidor.py

# Con la placa
python servidor\servidor.py            # imprime la clave
cd firmware\monitor_http
idf.py set-target esp32c6
idf.py menuconfig                      # Wi-Fi, URL del PC y clave
idf.py build flash monitor

# Figuras y versión Word de este informe
python scripts\generar_figuras.py
cd scripts; npm install; node informe_a_docx.js
```

---

## Anexo A — `firmware/monitor_http/main/main.c`

```c
/*
 * main.c - Monitoreo de variables en la nube mediante HTTP (ESP32-C6, ESP-IDF v6.1)
 * ================================================================================
 *
 * QUE HACE
 *   1. Se conecta al Wi-Fi con example_connect() e imprime la IP: es el codigo
 *      base de la practica "ESP32: Conexiones WIFI".
 *   2. Cada CONFIG_MONITOR_PERIODO_S segundos lee tres variables:
 *        field1  temperatura del chip, en C (mediana de 5 lecturas)
 *        field2  intensidad de la senal Wi-Fi (RSSI), en dBm
 *        field3  memoria RAM libre, en KiB
 *   3. Las envia con una peticion HTTP GET al servidor, con la misma API de
 *      ThingSpeak:
 *        GET /update?api_key=<CLAVE>&field1=29.42&field2=-58&field3=265
 *      El servidor responde con el numero de entrada que guardo (1, 2, 3...)
 *      o con 0 si la rechazo (clave incorrecta o envio demasiado seguido).
 *
 * HTTP: UNA CONEXION POR LECTURA
 *   A diferencia de MQTT, que mantiene una conexion TCP abierta, aqui cada
 *   envio abre la conexion, manda la peticion, lee la respuesta y la cierra.
 *   El registro muestra cuanto tarda cada envio (de abrir a cerrar).
 *
 * SERVIDOR
 *   servidor/servidor.py, en un PC de la misma red, hace el papel de la nube.
 *   Para usar ThingSpeak basta cambiar en menuconfig la URL por
 *   http://api.thingspeak.com y la clave por la Write API Key del canal.
 *
 * EN LA PLACA Y EN EL PC
 *   Este archivo es el mismo en los dos casos. plataforma_esp32c6.c lee el
 *   sensor real; plataforma_simulada.c (target linux) genera los valores.
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_err.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "protocol_examples_common.h"   // example_connect(): Wi-Fi de menuconfig

#include "plataforma.h"

static const char *TAG = "MONITOR_HTTP";

// Cada temperatura es la mediana de varias lecturas seguidas: en la practica de
// MQTT el sensor dio una vez un salto de +27,88 C, y la mediana lo descarta.
#define LECTURAS_POR_MUESTRA     5
#define PAUSA_ENTRE_LECTURAS_MS  20
#define LIMITE_ANOMALIA_C        5.0f

#define TAMANO_URL               256
#define TAMANO_RESPUESTA         32      // el servidor solo responde un numero
#define TIEMPO_MAXIMO_MS         5000    // espera maxima por una respuesta

typedef struct {
    float temperatura_c;
    int rssi_dbm;
    uint32_t memoria_libre_kib;
} variables_t;

/* -------------------------------------------------------- Variables ----- */

static int comparar(const void *a, const void *b)
{
    float primera = *(const float *)a, segunda = *(const float *)b;
    return (primera > segunda) - (primera < segunda);
}

// Lee el sensor LECTURAS_POR_MUESTRA veces y devuelve la mediana. Avisa de las
// lecturas que se alejan de ella, que la mediana deja fuera.
static esp_err_t leer_temperatura(float *mediana)
{
    float lecturas[LECTURAS_POR_MUESTRA];
    int validas = 0;
    for (int intento = 0; intento < LECTURAS_POR_MUESTRA; intento++) {
        if (plataforma_leer_temperatura(&lecturas[validas]) == ESP_OK) {
            validas++;
        }
        vTaskDelay(pdMS_TO_TICKS(PAUSA_ENTRE_LECTURAS_MS));
    }
    if (validas < 3) {
        return ESP_FAIL;
    }
    qsort(lecturas, validas, sizeof(float), comparar);
    *mediana = lecturas[validas / 2];
    for (int i = 0; i < validas; i++) {
        if (lecturas[i] - *mediana > LIMITE_ANOMALIA_C || *mediana - lecturas[i] > LIMITE_ANOMALIA_C) {
            ESP_LOGW(TAG, "Lectura anomala descartada: %.2f C (mediana %.2f C)", lecturas[i], *mediana);
        }
    }
    return ESP_OK;
}

static esp_err_t leer_variables(variables_t *v)
{
    esp_err_t resultado = leer_temperatura(&v->temperatura_c);
    if (resultado != ESP_OK) {
        return resultado;
    }
    if (plataforma_leer_rssi(&v->rssi_dbm) != ESP_OK) {
        v->rssi_dbm = 0;                 // sin datos del punto de acceso
    }
    v->memoria_libre_kib = plataforma_memoria_libre_kib();
    return ESP_OK;
}

/* ------------------------------------------------------------- HTTP ----- */

// Envia una lectura con GET /update y devuelve el numero de entrada que asigno
// el servidor (0 = rechazada, -1 = no hubo respuesta). Deja en *codigo el
// estado HTTP y en *duracion_ms lo que tardo de abrir la conexion a cerrarla.
static long enviar(const variables_t *v, int *codigo, int64_t *duracion_ms)
{
    char url[TAMANO_URL];
    snprintf(url, sizeof(url), "%s/update?api_key=%s&field1=%.2f&field2=%d&field3=%" PRIu32,
             CONFIG_MONITOR_URL_SERVIDOR, CONFIG_MONITOR_API_KEY,
             v->temperatura_c, v->rssi_dbm, v->memoria_libre_kib);

    esp_http_client_config_t configuracion = {
        .url = url,
        .method = HTTP_METHOD_GET,
        .timeout_ms = TIEMPO_MAXIMO_MS,
    };
    char respuesta[TAMANO_RESPUESTA + 1] = {0};
    long entrada = -1;
    *codigo = 0;

    int64_t inicio = plataforma_ms();
    esp_http_client_handle_t cliente = esp_http_client_init(&configuracion);
    if (cliente == NULL) {
        ESP_LOGE(TAG, "No se pudo crear el cliente HTTP");
        return -1;
    }
    esp_err_t resultado = esp_http_client_open(cliente, 0);     // 0: GET sin cuerpo
    if (resultado != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo conectar con %s: %s", CONFIG_MONITOR_URL_SERVIDOR,
                 esp_err_to_name(resultado));
    } else if (esp_http_client_fetch_headers(cliente) < 0) {
        ESP_LOGE(TAG, "El servidor no envio las cabeceras de la respuesta");
    } else {
        int leidos = esp_http_client_read_response(cliente, respuesta, TAMANO_RESPUESTA);
        *codigo = esp_http_client_get_status_code(cliente);
        if (leidos >= 0) {
            respuesta[leidos] = '\0';
            entrada = strtol(respuesta, NULL, 10);
        }
    }
    esp_http_client_close(cliente);
    esp_http_client_cleanup(cliente);
    *duracion_ms = plataforma_ms() - inicio;
    return entrada;
}

/* ------------------------------------------------------------ Tarea ----- */

static void tarea_monitor(void *argumentos)
{
    int aceptados = 0, rechazados = 0, fallidos = 0;
    for (int envio = 1; CONFIG_MONITOR_ENVIOS == 0 || envio <= CONFIG_MONITOR_ENVIOS; envio++) {
        int64_t inicio_ciclo = plataforma_ms();
        variables_t v;
        if (leer_variables(&v) != ESP_OK) {
            ESP_LOGE(TAG, "No se pudo leer el sensor de temperatura");
            fallidos++;
        } else {
            int codigo;
            int64_t duracion_ms;
            long entrada = enviar(&v, &codigo, &duracion_ms);
            if (entrada > 0) {
                aceptados++;
                ESP_LOGI(TAG, "Envio %d: T=%.2f C  RSSI=%d dBm  RAM=%" PRIu32 " KiB -> HTTP %d, entrada %ld (%" PRId64 " ms)",
                         envio, v.temperatura_c, v.rssi_dbm, v.memoria_libre_kib, codigo, entrada, duracion_ms);
            } else if (entrada == 0) {
                rechazados++;
                ESP_LOGW(TAG, "Envio %d rechazado: HTTP %d, respuesta 0 (clave incorrecta o envio muy seguido) (%" PRId64 " ms)",
                         envio, codigo, duracion_ms);
            } else {
                fallidos++;
                ESP_LOGE(TAG, "Envio %d sin respuesta (%" PRId64 " ms); se reintenta en el siguiente periodo",
                         envio, duracion_ms);
            }
        }
        // El periodo se cuenta desde el inicio del ciclo, no desde el final,
        // para que leer y enviar no retrasen los envios siguientes.
        int64_t transcurrido = plataforma_ms() - inicio_ciclo;
        int64_t espera = (int64_t)CONFIG_MONITOR_PERIODO_S * 1000 - transcurrido;
        if (espera > 0 && (CONFIG_MONITOR_ENVIOS == 0 || envio < CONFIG_MONITOR_ENVIOS)) {
            vTaskDelay(pdMS_TO_TICKS(espera));
        }
    }
    ESP_LOGI(TAG, "Fin: %d aceptados, %d rechazados, %d sin respuesta", aceptados, rechazados, fallidos);
#if CONFIG_IDF_TARGET_LINUX
    exit(0);                             // en el PC, terminar el programa
#else
    vTaskDelete(NULL);
#endif
}

/* --------------------------------------------------------- app_main ----- */

void app_main(void)
{
    ESP_LOGI(TAG, "Iniciando monitoreo HTTP -> %s cada %d s", CONFIG_MONITOR_URL_SERVIDOR,
             CONFIG_MONITOR_PERIODO_S);
    ESP_ERROR_CHECK(plataforma_iniciar());

    // Base de la practica de Wi-Fi: NVS, red, eventos, example_connect() e IP.
    esp_err_t resultado = nvs_flash_init();
    if (resultado == ESP_ERR_NVS_NO_FREE_PAGES || resultado == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        resultado = nvs_flash_init();
    }
    ESP_ERROR_CHECK(resultado);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(example_connect());
    plataforma_mostrar_ip();

    if (strcmp(CONFIG_MONITOR_API_KEY, "CLAVE_DE_ESCRITURA") == 0) {
        ESP_LOGW(TAG, "La clave es la de ejemplo: cambiela en menuconfig por la que imprime servidor.py");
    }

#if CONFIG_IDF_TARGET_LINUX
    tarea_monitor(NULL);                 // en linux, app_main ya corre en su propio hilo
#else
    xTaskCreate(tarea_monitor, "monitor_http", 6144, NULL, 5, NULL);
#endif
}
```

## Anexo B — `firmware/monitor_http/main/plataforma_esp32c6.c`

```c
/*
 * plataforma_esp32c6.c - Variables medidas en el ESP32-C6.
 *
 *   Temperatura  sensor integrado en el chip (driver temperature_sensor,
 *                componente esp_driver_tsens). Mide el silicio, no el aire:
 *                con el Wi-Fi encendido marca unos grados mas que el ambiente.
 *   RSSI         esp_wifi_sta_get_ap_info(): senal del punto de acceso.
 *   Memoria      esp_get_free_heap_size(): RAM libre.
 */
#include <stdio.h>
#include "plataforma.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "driver/temperature_sensor.h"

// Rango de medida del sensor: -10 a 80 C cubre una placa en interiores.
#define TEMPERATURA_MINIMA_SENSOR_C  -10
#define TEMPERATURA_MAXIMA_SENSOR_C   80

static temperature_sensor_handle_t sensor_de_temperatura;

esp_err_t plataforma_iniciar(void)
{
    temperature_sensor_config_t configuracion =
        TEMPERATURE_SENSOR_CONFIG_DEFAULT(TEMPERATURA_MINIMA_SENSOR_C, TEMPERATURA_MAXIMA_SENSOR_C);
    esp_err_t resultado = temperature_sensor_install(&configuracion, &sensor_de_temperatura);
    if (resultado == ESP_OK) {
        resultado = temperature_sensor_enable(sensor_de_temperatura);
    }
    return resultado;
}

esp_err_t plataforma_leer_temperatura(float *celsius)
{
    return temperature_sensor_get_celsius(sensor_de_temperatura, celsius);
}

esp_err_t plataforma_leer_rssi(int *dbm)
{
    wifi_ap_record_t punto_de_acceso;
    esp_err_t resultado = esp_wifi_sta_get_ap_info(&punto_de_acceso);
    if (resultado == ESP_OK) {
        *dbm = punto_de_acceso.rssi;
    }
    return resultado;
}

uint32_t plataforma_memoria_libre_kib(void)
{
    return esp_get_free_heap_size() / 1024;
}

int64_t plataforma_ms(void)
{
    return esp_timer_get_time() / 1000;
}

// Codigo de la practica "ESP32: Conexiones WIFI": IP de la interfaz Wi-Fi.
void plataforma_mostrar_ip(void)
{
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (netif == NULL) {
        printf("No hay interfaz\n");
        return;
    }
    esp_netif_ip_info_t ip_info;
    esp_netif_get_ip_info(netif, &ip_info);
    printf("IP: " IPSTR "\n", IP2STR(&ip_info.ip));
}
```

## Anexo C — Fuentes

- Espressif. *ESP HTTP Client*, ESP‑IDF Programming Guide v6.1. https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-reference/protocols/esp_http_client.html
- Espressif. *Running ESP‑IDF Applications on Host* (target `linux`). https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-guides/host-apps.html
- Espressif. Ejemplo `examples/protocols/esp_http_client` de ESP‑IDF v6.1.
- Espressif. *Temperature Sensor*, ESP‑IDF Programming Guide v6.1.
- MathWorks. *Write Data* y *Read Data*, documentación de la API REST de ThingSpeak. https://www.mathworks.com/help/thingspeak/writedata.html
