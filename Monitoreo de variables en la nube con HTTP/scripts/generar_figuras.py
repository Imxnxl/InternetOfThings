"""
generar_figuras.py - Figuras del informe a partir de docs/evidencias/.

  fig1_arquitectura.png  quien envia, quien guarda y quien grafica
  fig2_variables.png     las tres variables recibidas por el servidor (40 envios)
  fig3_bytes.png         bytes por lectura: HTTP al servidor propio, HTTP a
                         ThingSpeak (medido con curl) y MQTT (practica anterior)

Uso:  python scripts/generar_figuras.py     (desde la carpeta de la practica)
"""
import csv
import re
import statistics
from datetime import datetime

import matplotlib.patches as mp
import matplotlib.pyplot as plt

from figuras_comun import (EJE, EVID, PAGINA, SERIE_1, SUPERFICIE, TENUE, TINTA, TINTA_2,
                           estilo, guardar)

# Medidos en la practica de MQTT (docs/evidencias de esa carpeta): 72 B por
# lectura con MQTT y 623 B (126 de peticion + 497 de respuesta) con HTTP a
# api.thingspeak.com, medido con curl.
MQTT_B = 72
THINGSPEAK_PETICION_B, THINGSPEAK_RESPUESTA_B = 126, 497


def caja(ax, x, y, ancho, alto, titulo, detalle, borde=EJE):
    ax.add_patch(mp.FancyBboxPatch((x, y), ancho, alto, boxstyle="round,pad=0.02,rounding_size=0.08",
                                   facecolor=SUPERFICIE, edgecolor=borde, linewidth=1.1))
    ax.text(x + ancho / 2, y + alto * 0.64, titulo, ha="center", va="center", color=TINTA,
            fontsize=10.5, fontweight="bold")
    ax.text(x + ancho / 2, y + alto * 0.3, detalle, ha="center", va="center", color=TINTA_2, fontsize=8.5)


def flecha(ax, x0, y0, x1, y1, texto, arriba=True):
    ax.annotate("", (x1, y1), (x0, y0),
                arrowprops=dict(arrowstyle="-|>", color=SERIE_1, lw=1.4, shrinkA=0, shrinkB=0))
    ax.text((x0 + x1) / 2, (y0 + y1) / 2 + (0.2 if arriba else -0.2), texto, ha="center",
            va="bottom" if arriba else "top", color=TINTA_2, fontsize=8.3, family="monospace",
            bbox=dict(facecolor=PAGINA, edgecolor="none", pad=1.5))


def figura_arquitectura():
    fig, ax = plt.subplots(figsize=(9.6, 3.3))
    ax.set_xlim(0, 10)
    ax.set_ylim(0, 3.4)
    ax.axis("off")
    caja(ax, 0.1, 1.9, 2.6, 1.15, "ESP32-C6", "main.c + esp_http_client\nWi-Fi (example_connect)")
    caja(ax, 0.1, 0.25, 2.6, 1.15, "Simulación (PC)", "mismo main.c, target linux\ncontenedor espressif/idf:v6.1",
         borde=TENUE)
    caja(ax, 4.0, 1.1, 2.5, 1.25, "servidor.py", "canal 1 · API de ThingSpeak\ncanal.csv · peticiones.log")
    caja(ax, 7.6, 1.1, 2.3, 1.25, "tablero.html", "navegador\ngráficas cada 5 s")
    flecha(ax, 2.75, 2.45, 3.95, 1.95, "GET /update")
    flecha(ax, 2.75, 0.85, 3.95, 1.45, "GET /update", arriba=False)
    flecha(ax, 7.55, 1.72, 6.55, 1.72, "feeds.json")
    ax.text(5.25, 0.95, "respuesta: 200 + número de entrada\n400 y 0: otra clave · 200 y 0: antes de 15 s",
            ha="center", va="top", color=TENUE, fontsize=8, linespacing=1.5)
    guardar(fig, "fig1_arquitectura.png")


LINEA_ANOMALIA = re.compile(r"^W \((\d+)\) MONITOR_HTTP: Lectura anomala descartada: ([\d.]+) C \(mediana ([\d.]+)")
LINEA_ENVIO = re.compile(r"^I \((\d+)\) MONITOR_HTTP: Envio (\d+): .* entrada (\d+) \((\d+) ms\)")


def figura_variables():
    filas = list(csv.DictReader(open(EVID / "simulacion_canal.csv", encoding="utf-8")))
    t0 = datetime.fromisoformat(filas[0]["created_at"].replace("Z", "+00:00"))
    minutos = [(datetime.fromisoformat(f["created_at"].replace("Z", "+00:00")) - t0).total_seconds() / 60
               for f in filas]

    # Envios en los que la mediana descarto una lectura anomala: la anomalia
    # aparece justo antes de la linea "Envio N" correspondiente.
    anomalos, pendiente = [], False
    for linea in (EVID / "simulacion_consola.txt").read_text(encoding="utf-8").splitlines():
        if LINEA_ANOMALIA.match(linea):
            pendiente = True
        m = LINEA_ENVIO.match(linea)
        if m and pendiente:
            anomalos.append(int(m[3]))        # numero de entrada
            pendiente = False

    series = [("field1", "Temperatura del chip (°C)", float),
              ("field2", "RSSI (dBm)", int),
              ("field3", "Memoria libre (KiB)", int)]
    fig, ejes = plt.subplots(3, 1, figsize=(9.6, 6.4), sharex=True)
    for ax, (campo, nombre, tipo) in zip(ejes, series):
        valores = [tipo(f[campo]) for f in filas]
        ax.plot(minutos, valores, color=SERIE_1, lw=1.5, marker="o", ms=2.8)
        ax.set_ylabel(nombre, fontsize=9)
        estilo(ax)
        if campo == "field1":
            for f, x in zip(filas, minutos):
                if int(f["entry_id"]) in anomalos:
                    ax.axvline(x, color=TENUE, lw=0.8, ls=":")
            if anomalos:
                ax.text(1.0, 1.03, f"líneas punteadas: envíos con una lectura de +27,88 °C descartada "
                                   f"por la mediana ({len(anomalos)})", transform=ax.transAxes, ha="right",
                        va="bottom", fontsize=7.8, color=TINTA_2)
    ejes[-1].set_xlabel("Minutos desde la primera entrada")
    fig.align_ylabels(ejes)
    guardar(fig, "fig2_variables.png")
    return anomalos


LINEA_PETICION = re.compile(r"GET /update\?\S+ -> 200 cuerpo='[1-9]\d*' peticion=(\d+)B respuesta=(\d+)B")


def figura_bytes():
    pares = [(int(a), int(b)) for a, b in LINEA_PETICION.findall(
        (EVID / "simulacion_peticiones.log").read_text(encoding="utf-8"))]
    peticion = statistics.median(p for p, _ in pares)
    respuesta = statistics.median(r for _, r in pares)

    etiquetas = ["HTTP al servidor propio\n(esta práctica)", "HTTP a ThingSpeak\n(curl, práctica MQTT)",
                 "MQTT\n(práctica MQTT)"]
    peticiones = [peticion, THINGSPEAK_PETICION_B, MQTT_B]
    respuestas = [respuesta, THINGSPEAK_RESPUESTA_B, 0]
    fig, ax = plt.subplots(figsize=(9.6, 2.9))
    y = range(len(etiquetas))[::-1]
    ax.barh(y, peticiones, color=SERIE_1, height=0.55, label="Enviado por el dispositivo")
    ax.barh(y, respuestas, left=peticiones, color=SERIE_1, alpha=0.35, height=0.55,
            label="Respuesta del servidor")
    for yi, p, r in zip(y, peticiones, respuestas):
        ax.text(p + r + 8, yi, f"{p + r:.0f} B", va="center", color=TINTA, fontsize=9)
    ax.set_yticks(list(y), etiquetas, fontsize=9)
    ax.set_xlabel("Bytes de aplicación por lectura (sin cabeceras TCP/IP)")
    ax.set_xlim(0, max(p + r for p, r in zip(peticiones, respuestas)) * 1.15)
    ax.legend(loc="lower right", fontsize=8.5)
    estilo(ax)
    ax.grid(axis="y", visible=False)
    guardar(fig, "fig3_bytes.png")
    return peticion, respuesta, len(pares)


if __name__ == "__main__":
    figura_arquitectura()
    anomalos = figura_variables()
    peticion, respuesta, n = figura_bytes()
    print(f"anomalias descartadas en entradas: {anomalos}")
    print(f"bytes HTTP (mediana de {n} envios aceptados): peticion={peticion} respuesta={respuesta}")
