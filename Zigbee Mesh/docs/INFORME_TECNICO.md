# Informe técnico

## Zigbee Mesh: red en malla con el ESP32‑C6

**Práctica:** formar una red Zigbee en malla con los tres roles nativos (coordinador, router y end device) que reporte temperatura y humedad, con el SDK oficial esp-zigbee-sdk v2 sobre el ESP32‑C6. Solo se dispone de dos placas, así que la red se valida en dos fases (sección 3.2).

**Código y datos:** ver el `README.md` de esta carpeta, en el repositorio [github.com/Imxnxl/InternetOfThings](https://github.com/Imxnxl/InternetOfThings).

---

## 1. Introducción y objetivo

Las redes de sensores inalámbricos son una de las bases del Internet de las Cosas: nodos de bajo
costo y bajo consumo que miden variables del entorno y las hacen llegar a un punto central. Zigbee
es uno de los protocolos más usados para ese propósito en domótica e industria porque opera sobre
IEEE 802.15.4, permite topologías en malla que se reparan solas y contempla nodos alimentados por
batería que pasan la mayor parte del tiempo dormidos.

En esta práctica se diseñó y programó una red Zigbee en malla con los tres tipos de dispositivo que
define el estándar —Coordinador (ZC), Router (ZR) y End Device (ZED)— sobre el microcontrolador
ESP32-C6 de Espressif, que integra un radio IEEE 802.15.4 nativo. Los nodos sensores reportan
temperatura y humedad relativa al coordinador, que las muestra en el monitor serie y en un formato
estructurado (JSON) apto para guardarse como evidencia o integrarse con otras plataformas.

**Objetivo general.** Implementar una red Zigbee en malla con los roles ZC, ZR y ZED usando el
esp-zigbee-sdk v2 en ESP32-C6, de modo que los nodos sensores reporten temperatura y humedad al
coordinador.

**Objetivos específicos.**

1. Explicar los conceptos de IEEE 802.15.4 y de la pila Zigbee que intervienen en la solución.
2. Desarrollar el firmware de cada rol como un proyecto ESP-IDF independiente y compilable.
3. Reutilizar componentes comunes (sensor, temporizador de reintentos y botón) entre los tres roles.
4. Diseñar un End Device de bajo consumo basado en *deep sleep*.
5. Documentar la adaptación del caso de cuatro placas a las dos placas disponibles, así como sus
   limitaciones.

El código fuente está en la carpeta `Zigbee Mesh/` del repositorio del curso, organizado en un
proyecto ESP-IDF por rol más los componentes que comparten.

## 2. Marco teórico

### 2.1 IEEE 802.15.4

IEEE 802.15.4 define las dos capas inferiores (física y de acceso al medio) para redes inalámbricas
de baja tasa de datos y bajo consumo (IEEE, 2020). Zigbee se construye sobre ellas.

- **Capa física (PHY).** En la banda ISM de 2.4 GHz ofrece 16 canales, numerados del 11 al 26 y
  separados 5 MHz entre sí. Usa modulación O-QPSK con espectro ensanchado por secuencia directa y
  alcanza 250 kbit/s. Cada trama transporta como máximo 127 bytes, lo que obliga a protocolos
  compactos en las capas superiores.
- **Capa de acceso al medio (MAC).** Controla el acceso al canal mediante CSMA-CA (escuchar antes de
  transmitir), confirma las tramas con acuses de recibo (ACK) y define la asociación de un
  dispositivo a una red de área personal (PAN). Zigbee usa el modo sin *beacons*, en el que los
  nodos sin radio permanente obtienen sus mensajes pendientes mediante consultas (*polling*) a su
  padre, conocidas como transmisión indirecta.

### 2.2 Pila Zigbee

Sobre la PHY y la MAC de IEEE 802.15.4, la especificación Zigbee agrega las capas de red y de
aplicación (Connectivity Standards Alliance [CSA], 2023; Farahani, 2008). La Figura 1 resume la pila
y su relación con el código de esta práctica.

![Figura 1. Pila Zigbee sobre IEEE 802.15.4 y su relación con el firmware de la práctica.](evidencias/fig1_pila_zigbee.png)

- **NWK (red).** Asigna las direcciones cortas de 16 bits, descubre y mantiene rutas, reenvía
  tramas en la malla y cifra el tráfico con la clave de red.
- **APS (soporte de aplicación).** Entrega los mensajes a un *endpoint* concreto, mantiene la tabla
  de *binding* y las direcciones de grupo, y ofrece confirmación extremo a extremo (APS ACK).
- **ZDO (Zigbee Device Object).** Es la aplicación del *endpoint* 0. Se encarga del
  descubrimiento de dispositivos y servicios, del anuncio de nuevos nodos (*Device Announce*), de
  la gestión de la red y de la seguridad.
- **AF (Application Framework).** Aloja hasta 240 *endpoints* de aplicación. Cada uno se describe
  con un *simple descriptor*: perfil, tipo de dispositivo y listas de *clusters* de entrada y salida.
- **ZCL (Zigbee Cluster Library).** Define *clusters* estándar, es decir, conjuntos de atributos y
  comandos con un significado común entre fabricantes (Zigbee Alliance, s. f.-b).

### 2.3 Topologías y enrutamiento en malla

Zigbee admite tres topologías:

- **Estrella:** todos los nodos hablan solo con el coordinador. Es sencilla, pero su alcance se
  limita al del coordinador y este se vuelve un punto único de falla.
- **Árbol:** los routers extienden la cobertura y cada nodo tiene un padre; los mensajes suben y
  bajan por la jerarquía.
- **Malla:** los routers pueden comunicarse entre sí por varios caminos. Si un enlace falla, la red
  busca otra ruta.

En la malla, Zigbee usa un enrutamiento por demanda derivado de AODV (*Ad hoc On-Demand Distance
Vector*; Perkins et al., 2003). Cuando un router necesita llegar a un destino sin ruta conocida,
difunde una solicitud de ruta (*route request*); los nodos que la reenvían acumulan un costo basado
en la calidad de cada enlace (LQI), y el destino responde por el camino de menor costo (*route
reply*). Las rutas encontradas se guardan en las tablas de enrutamiento de los routers. Para el
tráfico de muchos nodos hacia un concentrador, como el de los sensores hacia el coordinador, existe
además el enrutamiento *many-to-one*, que evita que cada nodo tenga que descubrir su propia ruta.

### 2.4 Roles ZC, ZR y ZED y tipos FFD/RFD

IEEE 802.15.4 distingue dos clases de dispositivo: el **FFD** (*Full Function Device*), que puede
coordinar y enrutar, y el **RFD** (*Reduced Function Device*), que solo se comunica con su padre.
Zigbee define tres roles sobre esas clases:

| Rol | Clase | Función | Radio en reposo | Alimentación típica |
|-----------------|---------|--------------------------------------|----------------|--------------------|
| Coordinador (ZC) | FFD | Forma la red, elige canal y PAN ID; suele ser el Trust Center | Encendido | Red eléctrica / USB |
| Router (ZR) | FFD | Enruta tráfico, acepta hijos y guarda mensajes para hijos dormidos | Encendido | Red eléctrica / USB |
| End Device (ZED) | RFD | Mide y reporta; depende de un padre (ZC o ZR) | Apagado si es *sleepy* | Batería |

En el *Device Announce* que difunde cada nodo al unirse viaja un byte de capacidades (*capability*)
de la capa MAC: el bit 1 indica si el nodo es FFD (router) o RFD (end device), el bit 2 si está
alimentado por la red eléctrica y el bit 3 si mantiene el radio encendido en reposo
(`rx_on_when_idle`). El coordinador de esta práctica usa ese byte para identificar el rol de cada
nodo.

### 2.5 Direccionamiento

- **Dirección IEEE (EUI-64):** 64 bits, única y asignada de fábrica a cada radio.
- **Dirección de red (NWK):** 16 bits, asignada al unirse. El coordinador siempre es `0x0000`. En
  Zigbee PRO las demás se eligen de forma aleatoria (direccionamiento estocástico) y los conflictos
  se detectan y resuelven.
- **PAN ID:** 16 bits que identifican la red en el aire, acompañados de un *Extended PAN ID* de 64
  bits que la identifica de forma única.
- **Endpoint:** subdirección de 8 bits dentro de un nodo (1 a 240 para aplicaciones, 0 para el ZDO).
  Un mensaje de aplicación queda determinado por dirección NWK, *endpoint*, perfil (Home Automation,
  `0x0104`) y *cluster*.

### 2.6 Seguridad

En la red centralizada que se usa en esta práctica, el coordinador actúa como **Trust Center**:
autoriza la entrada de nodos y distribuye la **clave de red** (*network key*), una clave simétrica
de 128 bits que comparten todos los nodos. Con ella, la capa NWK cifra y autentica cada trama
mediante **AES-128 en modo CCM\***, que combina cifrado en modo contador con un código de
autenticación del mensaje (CSA, 2023). Cuando un nodo se une, el Trust Center le entrega la clave de
red cifrada con una **clave de enlace** (*link key*). Esa clave puede ser la clave global conocida
del estándar o una derivada de un *install code* propio del dispositivo; esta segunda opción es más
segura porque no se basa en un secreto público. Existe también la seguridad distribuida, en la que
no hay Trust Center y los routers entregan la clave.

### 2.7 Commissioning BDB

La especificación *Base Device Behavior* (BDB) unifica la forma en que un dispositivo entra a una
red (Zigbee Alliance, s. f.-a). Sus procedimientos principales son:

- **Inicialización:** al arrancar, el nodo revisa si ya pertenece a una red guardada en memoria no
  volátil y, de ser así, la recupera.
- **Formación de red (*network formation*):** el coordinador elige canal y PAN ID dentro de los
  conjuntos de canales primario y secundario y crea la red.
- **Network steering:** si el nodo no está en una red, busca redes abiertas y se une. Si ya está en
  una, "abre" la red (*permit join*) durante 180 s para que otros nodos puedan entrar.
- ***Finding & binding*** **y *touchlink*:** mecanismos opcionales para emparejar *endpoints* o
  unir dispositivos por proximidad. En esta práctica no se usan.

### 2.8 ZCL: clusters de medición y reporte de atributos

Los *clusters* tienen un lado **servidor**, que contiene los atributos (el sensor), y un lado
**cliente**, que los consulta o recibe (el coordinador). En esta práctica se usan dos clusters de
medición (Zigbee Alliance, s. f.-b):

| Cluster | ID | Atributo `MeasuredValue` | Codificación | Valor inválido |
|--------------------------|----------|-----------------|------------------------------|-----------------|
| Temperature Measurement | `0x0402` | `int16` | °C × 100 (24.50 °C → 2450) | `0x8000` |
| Relative Humidity Measurement | `0x0405` | `uint16` | %HR × 100, de 0 a 10000 | `0xFFFF` |

El servidor puede enviar el comando ***Report Attributes*** con el valor actual. Lo hace de forma
automática cuando un cliente le configura el reporte (*Configure Reporting*) y existe un *binding*
hacia él, o de forma explícita cuando la aplicación lo ordena con un destino fijo. Esta práctica
usa el reporte explícito (sección 3.3).

### 2.9 End devices *sleepy*

Un ZED *sleepy* apaga su radio la mayor parte del tiempo. Como no puede recibir en cualquier
momento, su **padre** (ZC o ZR) guarda los mensajes dirigidos a él hasta que el hijo los pide con
una consulta MAC (*data request* o *poll*). El padre mantiene al hijo en su tabla mientras reciba
señales de vida (*keep-alive*) dentro del **End Device Timeout** negociado; si ese plazo vence, lo
da de baja. En el ESP32-C6 el ahorro máximo se obtiene con el modo ***deep sleep***: se apagan la
CPU principal, el radio y la mayor parte de la memoria, y solo quedan activos el temporizador RTC y
una pequeña memoria de bajo consumo (*LP SRAM*). Al despertar, el chip se reinicia y la aplicación
arranca desde el principio, conservando únicamente las variables marcadas con `RTC_DATA_ATTR`.

### 2.10 ESP32-C6 y esp-zigbee-sdk v2

El ESP32-C6 integra un núcleo RISC-V de 32 bits de alto rendimiento (hasta 160 MHz), un núcleo
RISC-V de bajo consumo y radios Wi-Fi 6, Bluetooth LE e IEEE 802.15.4 que comparten una misma ruta
de RF (Espressif Systems, s. f.-a). Su radio 802.15.4 nativo permite ejecutar la pila Zigbee
completa en el propio chip, sin un coprocesador de radio. Dispone de un sensor de temperatura
interno y de GPIO de bajo consumo (LP GPIO 0–7), que son los únicos que pueden despertarlo de
*deep sleep*.

El **esp-zigbee-sdk** es el SDK oficial de Espressif para Zigbee (Espressif Systems, 2026a). Su
versión 2.x se basa en una pila Zigbee propia de Espressif y reemplaza a la serie 1.x, que
utilizaba la pila ZBOSS. El cambio rompió la compatibilidad: la API v1 (`esp_zb_*`,
`esp_zb_app_signal_handler`, componente `esp-zboss-lib`) fue sustituida por la API v2 (`ezb_*`,
`esp_zigbee_init`, componente `esp-zigbee-lib`). La biblioteca se distribuye precompilada por rol,
con una variante para coordinador/router (`zczr`) y otra para end device (`zed`), y se elige
mediante Kconfig (`CONFIG_ZB_ZCZR` o `CONFIG_ZB_ZED`). En esta práctica se usó la versión 2.0.5,
publicada el 16 de octubre de 2026 (Espressif Systems, 2026b).

## 3. Arquitectura propuesta

### 3.1 Caso de cuatro placas

El diseño de referencia consta de un coordinador conectado a una PC, un router con sensor alimentado
por USB y dos end devices *sleepy* con sensor (Figura 2). Los end devices se asocian al router o al
coordinador según el alcance, y el router reenvía sus reportes, de modo que la información puede
llegar al coordinador por más de un salto.

![Figura 2. Topología propuesta con cuatro placas (1 ZC, 1 ZR y 2 ZED).](evidencias/fig2_topologia_4_placas.png)

El firmware se diseñó para que ese escenario funcione **sin cambios de código**: el coordinador
acepta hasta 10 hijos directos (`max_children = 10`) y recuerda hasta 16 nodos, el router acepta
hijos, y todos los nodos sensores reportan a la dirección fija del coordinador (`0x0000`), sin
importar cuál sea su padre.

### 3.2 Adaptación a dos placas

Para la práctica solo se dispone de dos ESP32-C6 y no se adquirió hardware adicional. Por ello la
red se valida en dos fases (Figura 3): en la primera, la placa B funciona como router; en la
segunda, la misma placa se borra (`idf.py erase-flash`) y se programa como end device *sleepy*.
Borrar la memoria es necesario porque la NVS conserva la red y el tipo de dispositivo del firmware
anterior.

![Figura 3. Adaptación del caso a dos placas en dos fases.](evidencias/fig3_adaptacion_2_placas.png)

Con dos placas **no es posible demostrar el salto multi-hop** ZED → ZR → ZC, porque nunca coexisten
el router y el end device. El papel del router se evidencia de otra forma: el *Device Announce*
recibido por el coordinador lo identifica como FFD con radio siempre encendido, aparece en la tabla
de vecinos con tipo ZR y su firmware acepta hijos.

### 3.3 Decisiones de diseño

- **Reporte explícito al coordinador.** Cada sensor envía *Report Attributes* con destino fijo
  `0x0000` y *endpoint* 1, sin *binding* ni *Configure Reporting*. Así el comportamiento no depende
  de que el coordinador configure a cada nodo después de que se une, y funciona igual con un end
  device que pasa casi todo el tiempo dormido y no podría atender esa configuración.
- **Un *endpoint* por nodo.** El coordinador usa el *endpoint* 1 (perfil HA, dispositivo *Home
  Gateway*) con los clusters Basic e Identify como servidor y Temperature y Humidity como
  **cliente**; los sensores usan el *endpoint* 10 con esos mismos dos clusters como **servidor**.
- **Salida estructurada.** Cada vez que el coordinador recibe temperatura y humedad nuevas de un
  nodo, imprime una línea como
  `DATA {"src":"0x1a2b","role":"ZR","temp":24.50,"hum":41.20,"rssi":-45}`. El script
  `scripts/serial_monitor.py` la convierte en filas de un archivo CSV.
- **Componentes compartidos.** Los tres proyectos usan los componentes de `firmware/` mediante
  `EXTRA_COMPONENT_DIRS`: `th_sensor` (sensor), `alarm_timer` (reintentos y Kconfig de red) y
  `switch_driver` (botón). Los dos últimos provienen de los ejemplos del SDK (dominio público/CC0).

### 3.4 Estructura del repositorio

| Ruta | Contenido |
|------------------------------------------|----------------------------------------------------------|
| `firmware/th_sensor/` | Lectura de DHT11, DHT22 o sensor interno con humedad simulada (Kconfig) |
| `firmware/alarm_timer/` | Temporizador para reintentos de commissioning; Kconfig de canal y *endpoint* del ZC |
| `firmware/switch_driver/` | Botón BOOT con interrupción y cola (del SDK) |
| `firmware/sdkconfig.mbedtls_minimal` | Configuración reducida de mbedTLS (del SDK) |
| `firmware/coordinator/`, `firmware/router/`, `firmware/end_device/` | Un proyecto ESP-IDF independiente por rol |
| `scripts/serial_monitor.py` | Captura de las líneas `DATA` a CSV |
| `scripts/informe_a_docx.py` | Genera este informe en Word con pandoc |
| `docs/evidencias/` | Figuras y salida de `idf.py size` de cada rol |

## 4. Solución por rol

Los tres roles comparten la secuencia de arranque de los ejemplos del SDK v2: `nvs_flash_init()`,
creación de la tarea `Zigbee_main`, `esp_zigbee_init()`, registro del manejador de señales y del
modelo de datos (*endpoints* y *clusters*), `esp_zigbee_start(false)` y
`esp_zigbee_launch_mainloop()`. Toda llamada al stack hecha desde otra tarea (botón, tarea de
reporte) se protege con `esp_zigbee_lock_acquire()` y `esp_zigbee_lock_release()`.

### 4.1 Componente compartido `th_sensor`

El componente ofrece dos funciones, `th_sensor_init()` y `th_sensor_read(&temp, &hum)`, y el tipo de
sensor se elige en `menuconfig`:

- **Interno + humedad simulada (opción por defecto):** usa el driver `temperature_sensor` de ESP-IDF
  para leer el sensor del chip y genera una humedad pseudoaleatoria entre 40 % y 50 %. El log lo
  advierte al iniciar. Este modo permite probar la red sin hardware adicional, pero la temperatura
  corresponde a la del silicio, no a la del ambiente.
- **DHT11 / DHT22:** implementa el protocolo de un hilo del sensor. La duración de cada pulso se
  mide con `esp_timer_get_time()`, **sin deshabilitar interrupciones**, porque el radio 802.15.4 las
  necesita. Si una interrupción deforma un pulso, falla el *checksum* o vence un *timeout*, y la
  lectura se reintenta hasta tres veces respetando el intervalo mínimo del sensor.

La decodificación de la trama se aisló en una función pura y se verifica al iniciar con tramas
conocidas:

```c
/* Decodifica la trama de 5 bytes (función pura, se autoverifica en th_sensor_init). */
static esp_err_t dht_decode(const uint8_t d[5], bool dht22, float *temp_c, float *hum_pct)
{
    if ((uint8_t)(d[0] + d[1] + d[2] + d[3]) != d[4]) {
        return ESP_ERR_INVALID_CRC;
    }
    if (dht22) {
        int16_t raw_temp = ((d[2] & 0x7F) << 8) | d[3];
        *hum_pct         = ((d[0] << 8) | d[1]) / 10.0f;
        *temp_c          = ((d[2] & 0x80) ? -raw_temp : raw_temp) / 10.0f;  /* bit 15 = signo */
    } else {
        *hum_pct = d[0] + d[1] / 10.0f;
        *temp_c  = d[2] + d[3] / 10.0f; /* el DHT11 solo mide de 0 a 50 °C */
    }
    return ESP_OK;
}
```

### 4.2 Coordinador (ZC)

**Función en la red.** Forma la red, actúa como Trust Center, la mantiene abierta 180 s al arrancar
y recibe los reportes de todos los nodos. El botón BOOT reabre la red e imprime la tabla de vecinos
y la de nodos conocidos.

**Configuración.**

| Elemento | Valor |
|------------------------|----------------------------------------------------------------------------|
| `device_type` | `EZB_NWK_DEVICE_TYPE_COORDINATOR`, `zczr_config.max_children = 10` |
| Radio | `ESP_ZIGBEE_RADIO_MODE_NATIVE` |
| `sdkconfig.defaults` | `CONFIG_ZB_ENABLED=y`, `CONFIG_ZB_ZCZR=y`, tabla de particiones propia con `zb_fct` |
| Kconfig | Canal primario (13 por defecto), máscara secundaria (11–26) y *endpoint* del ZC (1) |
| Base | Ejemplo `home_automation_devices/thermostat` del SDK v2 |

**Flujo de señales.** La Figura 4 muestra la secuencia: inicialización, formación de la red,
*steering* (apertura de 180 s), anuncio del nodo nuevo y recepción de reportes. Si una etapa falla,
se reprograma con `alarm_timer_schedule()` un segundo después.

![Figura 4. Secuencia de señales del coordinador.](evidencias/fig4_secuencia_coordinador.png)

**Fragmentos clave.** El *endpoint* se arma a mano para declarar los clusters de medición como
cliente:

```c
ezb_af_ep_config_t ep_config = {
    .ep_id          = ESP_ZIGBEE_COORDINATOR_EP_ID,   /* 1 */
    .app_profile_id = EZB_AF_HA_PROFILE_ID,           /* Home Automation 0x0104 */
    .app_device_id  = EZB_ZHA_HOME_GATEWAY_DEVICE_ID,
};
ezb_af_ep_desc_t ep_desc = ezb_af_create_endpoint_desc(&ep_config);
/* ... Basic e Identify como servidor ... */
/* Clusters cliente: el coordinador recibe (no mide) temperatura y humedad */
ezb_af_endpoint_add_cluster_desc(ep_desc,
    ezb_zcl_temperature_measurement_create_cluster_desc(NULL, EZB_ZCL_CLUSTER_CLIENT));
ezb_af_endpoint_add_cluster_desc(ep_desc,
    ezb_zcl_rel_humidity_measurement_create_cluster_desc(NULL, EZB_ZCL_CLUSTER_CLIENT));
```

Al recibir un *Device Announce* se guarda la *capability* del nodo, y con ella se deduce su rol. Si
el coordinador se reinició y no tiene ese dato, consulta la tabla de vecinos:

```c
static const char *zc_node_role(const zc_node_t *node, ezb_shortaddr_t short_addr)
{
    if (node && node->announced) {
        return (node->capability & MAC_CAP_DEVICE_TYPE_FFD) ? "ZR" : "ZED";
    }
    /* Sin Device Announce (p. ej. el ZC se reinició): se consulta la tabla de vecinos */
    ezb_nwk_info_iterator_t iterator = EZB_NWK_INFO_ITERATOR_INIT;
    ezb_nwk_neighbor_info_t nbr_info;
    while (ezb_nwk_get_next_neighbor(&iterator, &nbr_info) == EZB_ERR_NONE) {
        if (nbr_info.short_addr == short_addr) {
            return zc_device_type_to_string(nbr_info.device_type);
        }
    }
    return "?";
}
```

Los reportes llegan por `EZB_ZCL_CORE_REPORT_ATTR_CB_ID`. El manejador convierte los valores
(`int16 / 100` y `uint16 / 100`), los guarda por nodo y, cuando ya llegaron la temperatura y la
humedad del mismo ciclo, imprime la línea `DATA`:

```c
/* Una línea DATA por ciclo, cuando ya llegaron la temperatura y la humedad nuevas */
if (node && node->fresh == (NODE_FRESH_TEMP | NODE_FRESH_HUM)) {
    printf("DATA {\"src\":\"0x%04hx\",\"role\":\"%s\",\"temp\":%.2f,\"hum\":%.2f,\"rssi\":%d}\n",
           src_addr, zc_node_role(node, src_addr), node->temp, node->hum, header->rssi);
    node->fresh = 0;
}
```

**Consumo y alimentación.** El coordinador mantiene el radio siempre encendido para recibir y
enrutar, por lo que se alimenta por USB desde la PC, que además recibe el monitor serie.

### 4.3 Router (ZR)

**Función en la red.** Se une a la red mediante *network steering*, lee el sensor periódicamente y
reporta al coordinador. Como mantiene el radio encendido y acepta hijos, también puede ser padre de
end devices y reenviar tráfico de otros nodos de la malla. El botón BOOT fuerza un reporte inmediato
y abre la red 180 s.

**Configuración.** No existe un ejemplo oficial de router en el SDK v2. Se partió del ejemplo
`temperature_sensor`, que es un end device, y se hicieron tres cambios: el `device_type`, la
configuración `zczr_config` y la biblioteca `CONFIG_ZB_ZCZR`.

| Elemento | Valor |
|------------------------|----------------------------------------------------------------------------|
| `device_type` | `EZB_NWK_DEVICE_TYPE_ROUTER`, `zczr_config.max_children = 10` |
| `sdkconfig.defaults` | `CONFIG_ZB_ENABLED=y`, `CONFIG_ZB_ZCZR=y` |
| Kconfig | `ROUTER_REPORT_INTERVAL_S` (10 s por defecto, de 5 a 3600 s) |
| *Endpoint* 10 | Temperature Sensor (Basic, Identify y Temperature como servidor) + Relative Humidity como servidor |
| Basic `PowerSource` | Fuente de corriente directa (USB) |

**Flujo de señales.** Al confirmarse la unión (`EZB_BDB_SIGNAL_STEERING`) o al recuperar la red
guardada (`EZB_BDB_SIGNAL_DEVICE_REBOOT`), se crea una única tarea de reporte (Figura 5). Esa tarea
es la única que lee el sensor; el botón solo la despierta antes de tiempo con una notificación, de
modo que nunca hay dos lecturas del DHT al mismo tiempo.

![Figura 5. Secuencia del router: unión a la red y ciclo de reporte.](evidencias/fig5_secuencia_router.png)

**Fragmento clave: reporte explícito.**

```c
/* Reporte explícito: destino fijo = coordinador (0x0000), sin binding ni configure-reporting */
ezb_zcl_report_attr_cmd_t report_attr_cmd = {
    .cmd_ctrl = {
        .fc.direction          = EZB_ZCL_CMD_DIRECTION_TO_CLI,  /* del servidor al cliente */
        .dst_addr.addr_mode    = EZB_ADDR_MODE_SHORT,
        .dst_addr.u.short_addr = 0x0000,
        .dst_ep                = CONFIG_ZB_MESH_ZC_ENDPOINT,
        .src_ep                = ESP_ZIGBEE_SENSOR_EP_ID,
        .cluster_id            = EZB_ZCL_CLUSTER_ID_TEMPERATURE_MEASUREMENT,
    },
    .payload.attr_id = EZB_ZCL_ATTR_TEMPERATURE_MEASUREMENT_MEASURED_VALUE_ID,
};
ezb_err_t ret = ezb_zcl_report_attr_cmd_req(&report_attr_cmd);
/* ... se repite con el cluster 0x0405 y su atributo MeasuredValue ... */
```

Antes del envío, `ezb_zcl_set_attr_value()` actualiza los atributos `MeasuredValue` de ambos
clusters, de modo que una lectura de atributos (*Read Attributes*) también devolvería el último
valor.

**Consumo y alimentación.** El router no puede dormir porque debe escuchar a sus hijos y enrutar,
así que se alimenta por USB.

### 4.4 End Device *sleepy* (ZED)

**Función en la red.** Es el nodo de bajo consumo. En cada ciclo despierta, mide, se reincorpora a
la red, envía sus dos reportes y vuelve a *deep sleep*.

**Configuración.**

| Elemento | Valor |
|------------------------|----------------------------------------------------------------------------|
| `device_type` | `EZB_NWK_DEVICE_TYPE_END_DEVICE`, `ed_timeout = EZB_NWK_ED_TIMEOUT_64MIN`, `keep_alive = 4000` ms |
| Radio en reposo | `ezb_nwk_set_rx_on_when_idle(false)` (RFD *sleepy*) |
| `sdkconfig.defaults` | `CONFIG_ZB_ZED=y` y opciones de *deep sleep* del ejemplo (reloj RTC interno, omitir la validación del arranque al despertar) |
| Kconfig | `ZED_SLEEP_PERIOD_S` (30 s por defecto); GPIO de despertar `GPIO_EXT1_WAKEUP_SOURCE` (7) |
| Basic `PowerSource` | Batería |
| Base | Ejemplo `sleepy_devices/deep_sleep_end_device` del SDK v2 |

**Flujo de señales.** La Figura 6 muestra un ciclo completo. La lectura del sensor se hace en
`app_main()` **antes** de iniciar el stack, para que la medición no compita con el radio y para que
el tiempo despierto se dedique a comunicar. La primera vez el nodo se une por *steering*; en los
ciclos siguientes, la señal `EZB_BDB_SIGNAL_DEVICE_REBOOT` indica que recuperó la red guardada en
NVS.

![Figura 6. Ciclo de trabajo del end device sleepy.](evidencias/fig6_secuencia_end_device.png)

**Fragmentos clave.** Las variables que deben sobrevivir al *deep sleep* se colocan en memoria RTC,
y el despertar se configura por temporizador y por GPIO:

```c
/* Sobreviven al deep sleep (memoria RTC) */
static RTC_DATA_ATTR uint32_t       s_wake_count;
static RTC_DATA_ATTR struct timeval s_sleep_time;

/* El BOOT (GPIO9) no puede despertar al C6: ext1 solo acepta los LP GPIO 0-7 */
esp_sleep_enable_timer_wakeup((uint64_t)CONFIG_ZED_SLEEP_PERIOD_S * 1000000);
esp_sleep_enable_ext1_wakeup(BIT(CONFIG_GPIO_EXT1_WAKEUP_SOURCE), ESP_EXT1_WAKEUP_ANY_LOW);
```

Los reportes del ZED desactivan la respuesta por defecto (`fc.dis_default_rsp = 1`). Así el
coordinador no genera una respuesta que el padre tendría que guardar para un nodo que está a punto
de dormirse. Tras enviar, un temporizador de 2 s da margen para que las tramas salgan y luego llama a
`esp_deep_sleep_start()`:

```c
static void esp_zed_report_and_sleep(void)
{
    /* ... */
    if (s_reading_ok) {
        ezb_err_t ret = esp_zigbee_report_measurements(s_temp_c, s_hum_pct);
        /* ... log del resultado ... */
    }
    ESP_ERROR_CHECK(esp_timer_start_once(s_sleep_timer, ESP_ZED_AWAKE_AFTER_TX_MS * 1000));
}
```

**Consumo y alimentación.** El consumo promedio de un nodo con ciclo de trabajo puede estimarse como

$$I_{prom} = \frac{I_{activo}\, t_{activo} + I_{sueño}\, t_{sueño}}{t_{activo} + t_{sueño}}$$

Con el radio activo, el consumo del chip es del orden de decenas de miliamperios; en *deep sleep*,
la hoja de datos del fabricante lo sitúa en el orden de microamperios (Espressif Systems, s. f.-a).
Por eso el promedio depende sobre todo de cuánto tiempo pasa despierto el nodo en cada ciclo: lectura,
reincorporación a la red, envío y el margen de 2 s. No se midió el consumo real; además, en una
tarjeta de desarrollo el regulador, el LED y el convertidor USB-serie consumen más que el propio
chip, de modo que una estimación de autonomía con batería requeriría un módulo sin esos componentes.

## 5. Compilación y flasheo

### 5.1 Entorno

| Herramienta | Versión utilizada |
|----------------------------------|------------------------------------------------------------------|
| Placa | nanoESP32-C6 v1.0 (MuseLab), módulo ESP32-C6-WROOM-1 |
| Sistema operativo | Windows 11 Pro |
| ESP-IDF | v6.1 (línea de comandos, `export.ps1`) |
| Compilador | GCC 15.2.0 (`riscv32-esp-elf`) |
| CMake | 4.0.3 |
| Python (entorno de ESP-IDF) | 3.13 |
| esp-zigbee-lib | 2.0.5 (descargada por el *IDF Component Manager*) |
| Target | `esp32c6` |

El SDK recomienda ESP-IDF v5.5.4, pero en el equipo estaba instalada la v6.1. Antes de usarla se
verificó que la integración continua del propio SDK también compila contra v6.0 y v6.1. Con eso se
decidió trabajar con la v6.1 y documentarlo, en lugar de instalar otra versión el día de la entrega.

### 5.2 Pasos

Desde PowerShell, en la carpeta de cada rol:

```powershell
. C:\esp\v6.1\esp-idf\export.ps1    # activa el entorno de ESP-IDF
cd firmware\coordinator              # o router / end_device
idf.py build                         # el target esp32c6 viene en sdkconfig.defaults
idf.py -p COMx erase-flash           # obligatorio al cambiar el rol de una placa
idf.py -p COMx flash monitor
```

La primera compilación de cada rol descarga `espressif/esp-zigbee-lib` 2.0.5 según el archivo
`main/idf_component.yml`. Las opciones propias de la práctica (canal, *endpoint* del coordinador,
tipo de sensor, periodo de reporte y de sueño) se ajustan con `idf.py menuconfig`.

### 5.3 Problemas encontrados

1. **API v1 frente a API v2.** Casi todos los tutoriales disponibles, e incluso los ejemplos Zigbee
   que trae ESP-IDF v6.1 en `examples/zigbee`, usan la API v1 (`esp_zb_*` y `esp-zboss-lib` ~1.6).
   Ese código no compila con el SDK v2. Se descartaron esas fuentes y se tomaron como base los
   ejemplos `thermostat`, `temperature_sensor` y `deep_sleep_end_device` del repositorio
   esp-zigbee-sdk. Cada firma se verificó en los encabezados de `esp-zigbee-lib` 2.0.5.
2. **Versión de ESP-IDF.** Se encontró instalada la v6.1 en lugar de la v5.5.4 recomendada; el
   criterio para mantenerla se explica en la sección 5.1.
3. **Ausencia de ejemplo de router.** Se construyó a partir del sensor de temperatura, cambiando el
   tipo de dispositivo y la biblioteca a ZC/ZR (sección 4.3).
4. **Despertar por botón.** El diseño original contemplaba despertar al ZED con el botón BOOT, pero
   ese botón está en GPIO9 y el ESP32-C6 solo admite despertar externo (ext1) desde los LP GPIO 0–7.
   Se usó GPIO7, igual que el ejemplo del SDK (en la nanoESP32-C6, posición 9 del conector
   izquierdo J1), al que se conecta un botón o un cable a tierra.
5. **Rutas largas en Windows.** El proyecto está en una ruta con espacios y el soporte de rutas
   largas de Windows (`LongPathsEnabled`) estaba desactivado. Las tres compilaciones terminaron sin
   errores; en caso de fallas por longitud de ruta, la solución documentada es activar esa opción o
   mover el repositorio a una ruta corta.
6. **Avisos durante la configuración.** El archivo `sdkconfig.mbedtls_minimal` incluye símbolos de
   versiones anteriores de ESP-IDF que la v6.1 ya no reconoce, por lo que se emiten avisos `NOTE:
   unknown kconfig symbol`. CMake también advierte sobre dependencias internas entre componentes de
   la propia ESP-IDF (`wpa_supplicant` y `esp_wifi`). Ninguno de esos avisos proviene del código de
   la práctica ni afecta al resultado.
7. **Borrado de la memoria al cambiar de rol.** La NVS guarda la red y el tipo de dispositivo, de
   modo que la placa B debe borrarse con `erase-flash` entre la fase 1 y la fase 2.

### 5.4 Evidencia de compilación

Los tres proyectos compilaron con ESP-IDF v6.1 para `esp32c6` sin advertencias del compilador
(0 líneas `warning:` en cada registro de compilación). La tabla resume la salida de `idf.py size`;
la salida completa está en `docs/evidencias/`.

| Rol | Binario de la aplicación | Código en flash | DIRAM usada | Libre en la partición de 940 KB |
|------------------|----------------------|----------------------|-----------------|---------------------|
| Coordinador (ZC) | 519,296 B (`0x7ec80`) | 447,822 B | 81,145 B (17.95 %) | 443,264 B (46 %) |
| Router (ZR) | 522,064 B (`0x7f750`) | 450,234 B | 81,155 B (17.95 %) | 440,496 B (46 %) |
| End Device (ZED) | 506,768 B (`0x7bb90`) | 426,590 B | 89,451 B (19.79 %) | 455,792 B (47 %) |

Observaciones:

- El ZED es el binario más pequeño porque enlaza la biblioteca `zed`, sin las funciones de
  enrutamiento ni de gestión de hijos de la biblioteca `zczr`. Usa más DIRAM (unos 8 KB más de `.text`
  en IRAM), presumiblemente por el código de *deep sleep* que debe ejecutarse desde RAM interna. Es
  también el único que ocupa LP SRAM de forma apreciable (192 B), donde residen sus variables
  `RTC_DATA_ATTR` (los 20 B de la sección `.data`) y código de bajo consumo.
- Para verificar también el driver del DHT, el router se compiló una segunda vez con
  `CONFIG_TH_SENSOR_DHT11=y` (GPIO 2). El resultado fue un binario de 519,760 B (`0x7ee50`) sin
  advertencias (`docs/evidencias/router_dht11_build.txt`).
- El script de captura se verificó con su prueba integrada: `python scripts/serial_monitor.py
  --selftest` imprime `selftest OK`.

## 6. Resultados, limitaciones y trabajo futuro

### 6.1 Resultados

El resultado verificable de esta práctica es el firmware de los tres roles, completo y compilado. No
hubo presentación física ni se ejecutó el firmware en las placas, por lo que **este informe no
incluye registros del monitor serie ni mediciones**. Lo que sigue describe la **salida esperada**
según el código, y no es una captura real. Los valores marcados con `X` dependen de cada ejecución.

> **Salida esperada (no es una captura real).** Coordinador al formar la red:
> `Red formada: PAN ID 0xXXXX (EXT 0xXXXXXXXXXXXXXXXX), canal 13, dirección corta 0x0000`,
> seguida de `Red 0xXXXX abierta durante 180 s`. Cuando se une el router:
> `Device Announce: short 0xXXXX, ... -> FFD (router), alimentado por red, rx_on_when_idle=1`,
> y cada 10 s dos mensajes `Reporte de 0xXXXX ...` y una línea
> `DATA {"src":"0xXXXX","role":"ZR","temp":XX.XX,"hum":XX.XX,"rssi":-XX}`.
> En la fase 2, el anuncio del end device debería indicar `RFD (end device), batería,
> rx_on_when_idle=0`, y su línea `DATA` debería aparecer con `"role":"ZED"` aproximadamente cada
> 30 s más el tiempo que tarda en despertar y reincorporarse.

Cuando se ejecute en las placas, la evidencia real se obtiene así: `idf.py monitor` en cada placa
para los registros, y `scripts/serial_monitor.py` conectado al coordinador para generar el CSV con
las columnas `host_time, src, role, temp, hum, rssi`.

### 6.2 Limitaciones

- **Sin ejecución en hardware.** Todo lo verificado es la compilación y la lógica que se puede
  probar sin placas (decodificación del DHT y análisis de las líneas `DATA`).
- **Multi-hop no demostrable con dos placas**, como se explicó en la sección 3.2.
- **Sensor.** En el modo por defecto, la temperatura es la del chip (más alta que la del ambiente y
  creciente con la actividad del radio) y la humedad es simulada. El driver DHT, por no deshabilitar
  interrupciones, depende de sus reintentos; su tasa real de lecturas fallidas no se ha medido.
- **Seguridad de demostración.** Los nodos entran con la clave de enlace global del estándar
  (`install_code_policy = false`). Para un despliegue real conviene usar *install codes*.
- **Estado del coordinador en RAM.** La tabla de nodos y anuncios se pierde si el coordinador se
  reinicia. Un end device que esté detrás de un router aparecería con rol `"?"` hasta volver a
  anunciarse.
- **Reintentos del ZED.** Si el end device no encuentra la red, reintenta cada segundo sin un límite
  de tiempo despierto, lo cual sería costoso con batería.

### 6.3 Trabajo futuro

- Probar las dos fases en las placas y sustituir la salida esperada por registros y CSV reales.
- Ampliar a cuatro placas para demostrar el salto multi-hop y la reconfiguración de rutas al
  apagar el router.
- Agregar un límite de tiempo despierto al ZED y medir su consumo real con un módulo sin tarjeta
  de desarrollo.
- Integrar los datos con **Home Assistant**, ya sea publicando las líneas `DATA` en MQTT desde la
  PC o usando un coordinador compatible con ZHA o Zigbee2MQTT.
- Activar *install codes* y reportes con umbral de cambio para reducir tráfico.

## 7. Conclusiones

Se implementó una red Zigbee con los tres roles del estándar sobre ESP32-C6, usando la API v2 del
esp-zigbee-sdk. Cada rol quedó como un proyecto ESP-IDF independiente que compila sin advertencias,
y los tres comparten los componentes del sensor, los reintentos y el botón. El mismo firmware escala
del escenario de dos placas al de cuatro sin modificaciones.

El trabajo mostró en la práctica la división de responsabilidades de Zigbee. El coordinador forma la
red y funge como Trust Center. El router permanece despierto para enrutar y dar servicio a sus
hijos. El end device *sleepy* minimiza el tiempo con el radio encendido y depende de su padre para
no perder mensajes. También quedó claro que la forma de reportar influye en el consumo: el reporte
explícito hacia `0x0000`, sin *binding* ni configuración remota, simplifica el flujo y se adapta
bien a un nodo que duerme la mayor parte del tiempo.

Por último, la principal dificultad técnica no fue el protocolo sino el ecosistema. El cambio de API
entre las versiones 1.x y 2.x del SDK deja obsoleta casi toda la documentación informal disponible,
por lo que fue indispensable trabajar con los ejemplos oficiales y verificar cada función en los
encabezados de la biblioteca. La validación en hardware y la demostración del salto multi-hop
quedan como siguiente paso, condicionadas a la disponibilidad de más placas.

## Referencias

Connectivity Standards Alliance. (2023). *Zigbee specification* (Revision 23). Connectivity
Standards Alliance. https://csa-iot.org/all-solutions/zigbee/

Espressif Systems. (s. f.-a). *ESP32-C6 series datasheet*. Recuperado el 21 de octubre de 2026, de
https://www.espressif.com/sites/default/files/documentation/esp32-c6_datasheet_en.pdf

Espressif Systems. (s. f.-b). *ESP-IDF programming guide (v6.1) para ESP32-C6*. Recuperado el 21 de
octubre de 2026, de https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32c6/

Espressif Systems. (2026a). *esp-zigbee-sdk* (Versión 2.0.5) [Software]. GitHub.
https://github.com/espressif/esp-zigbee-sdk

Espressif Systems. (2026b). *ESP Zigbee SDK release notes*. GitHub.
https://github.com/espressif/esp-zigbee-sdk/blob/main/RELEASE_NOTES.md

Farahani, S. (2008). *ZigBee wireless networks and transceivers*. Newnes.

IEEE. (2020). *IEEE standard for low-rate wireless networks* (IEEE Std 802.15.4-2020). IEEE.

Perkins, C., Belding-Royer, E., & Das, S. (2003). *Ad hoc on-demand distance vector (AODV) routing*
(RFC 3561). Internet Engineering Task Force. https://doi.org/10.17487/RFC3561

Zigbee Alliance. (s. f.-a). *Base device behavior specification* (Versión 3.0.1; Documento 13-0402).
Zigbee Alliance.

Zigbee Alliance. (s. f.-b). *Zigbee cluster library specification* (Revisión 8; Documento 07-5123-08).
Zigbee Alliance.
