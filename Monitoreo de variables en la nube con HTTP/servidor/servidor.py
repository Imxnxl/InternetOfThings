"""
servidor.py - La "nube" de la practica: un canal de datos con la API de ThingSpeak.

Sustituye a ThingSpeak (no hubo cuenta de MathWorks). Habla la misma API, asi
que el firmware no cambia si despues se usa ThingSpeak:

  GET  /update?api_key=CLAVE&field1=..&field2=..   guarda una entrada
  POST /update   (mismo formulario en el cuerpo)
       -> 200 y el numero de entrada (1, 2, 3...)
       -> 400 y "0" si la clave no es la del canal
       -> 200 y "0" si llega antes de PERIODO_MINIMO_S desde la anterior
          (ThingSpeak gratuito: un dato cada 15 s)
  GET  /channels/1/feeds.json?results=N          ultimas N entradas (JSON)
  GET  /channels/1/feeds/last.json                ultima entrada
  GET  /                                          tablero.html (graficas)

Cada entrada se guarda en datos/canal.csv, y cada peticion se anota en
datos/peticiones.log con los bytes que entraron y salieron (para comparar
HTTP con MQTT en el informe).

Uso:
  python servidor.py                      # puerto 8080, clave al azar
  python servidor.py --clave MICLAVE --puerto 8080 --periodo-minimo 15

Solo usa la biblioteca estandar de Python 3.
"""
import argparse
import csv
import json
import re
import secrets
import threading
import time
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

AQUI = Path(__file__).resolve().parent
CAMPOS = [f"field{i}" for i in range(1, 9)]
NOMBRES = {"field1": "Temperatura (C)", "field2": "RSSI (dBm)", "field3": "Memoria libre (KiB)"}
ID_CANAL = 1


class Canal:
    """Las entradas del canal, en memoria y en un CSV. Seguro entre hilos."""

    def __init__(self, clave, periodo_minimo_s, carpeta):
        self.clave = clave
        self.periodo_minimo_s = periodo_minimo_s
        self.entradas = []
        self.ultima_hora = None            # time.monotonic() de la ultima aceptada
        self.cerrojo = threading.Lock()
        carpeta.mkdir(parents=True, exist_ok=True)
        self.csv = carpeta / "canal.csv"
        self.log = carpeta / "peticiones.log"
        # Cada arranque es un canal nuevo: CSV y registro empiezan vacios.
        with open(self.csv, "w", newline="", encoding="utf-8") as f:
            csv.writer(f).writerow(["created_at", "entry_id"] + CAMPOS)
        self.log.write_text("", encoding="utf-8")

    def guardar(self, parametros):
        """Devuelve (codigo_http, cuerpo) como lo haria ThingSpeak."""
        if parametros.get("api_key") != self.clave:
            return 400, "0"
        campos = {c: parametros[c] for c in CAMPOS if c in parametros}
        if not campos or not all(_es_numero(v) for v in campos.values()):
            return 200, "0"
        with self.cerrojo:
            ahora = time.monotonic()
            if self.ultima_hora is not None and ahora - self.ultima_hora < self.periodo_minimo_s:
                return 200, "0"
            self.ultima_hora = ahora
            entrada = {
                "created_at": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
                "entry_id": len(self.entradas) + 1,
                **{c: campos.get(c) for c in CAMPOS},
            }
            self.entradas.append(entrada)
            with open(self.csv, "a", newline="", encoding="utf-8") as f:
                csv.writer(f).writerow([entrada["created_at"], entrada["entry_id"]]
                                       + [entrada[c] or "" for c in CAMPOS])
            return 200, str(entrada["entry_id"])

    def feeds(self, resultados):
        with self.cerrojo:
            ultimas = self.entradas[-resultados:] if resultados > 0 else []
            ultimo = self.entradas[-1]["entry_id"] if self.entradas else 0
        canal = {"id": ID_CANAL, "name": "Monitoreo ESP32-C6", "last_entry_id": ultimo,
                 **{c: n for c, n in NOMBRES.items()}}
        return {"channel": canal, "feeds": ultimas}


def _es_numero(texto):
    try:
        float(texto)
        return True
    except ValueError:
        return False


class _ContadorDeBytes:
    """Envuelve la salida del socket para contar los bytes de la respuesta."""

    def __init__(self, salida):
        self.salida, self.bytes = salida, 0

    def write(self, datos):
        self.bytes += len(datos)
        return self.salida.write(datos)

    def __getattr__(self, nombre):          # closed, flush, close... del socket original
        return getattr(self.salida, nombre)


class Manejador(BaseHTTPRequestHandler):
    canal: Canal = None                    # lo asigna crear_servidor()
    protocol_version = "HTTP/1.1"
    server_version = "MonitorHTTP/1.0"

    def setup(self):
        super().setup()
        self.wfile = _ContadorDeBytes(self.wfile)

    # --- rutas ---------------------------------------------------------
    def do_GET(self):
        ruta = urlsplit(self.path)
        parametros = {k: v[0] for k, v in parse_qs(ruta.query).items()}
        if ruta.path == "/update":
            self._responder(*self.canal.guardar(parametros))
        elif ruta.path == f"/channels/{ID_CANAL}/feeds.json":
            texto = parametros.get("results", "100")
            resultados = int(texto) if texto.isdigit() else 100
            self._json(self.canal.feeds(min(max(resultados, 0), 8000)))
        elif ruta.path == f"/channels/{ID_CANAL}/feeds/last.json":
            feeds = self.canal.feeds(1)["feeds"]
            self._json(feeds[0] if feeds else -1)
        elif ruta.path in ("/", "/tablero.html"):
            self._responder(200, (AQUI / "tablero.html").read_bytes(), "text/html; charset=utf-8")
        else:
            self._responder(404, "0")

    def do_POST(self):
        largo = int(self.headers.get("Content-Length", 0) or 0)
        self._cuerpo = self.rfile.read(largo) if largo else b""
        if urlsplit(self.path).path != "/update":
            return self._responder(404, "0")
        parametros = {k: v[0] for k, v in parse_qs(self._cuerpo.decode("utf-8", "replace")).items()}
        self._responder(*self.canal.guardar(parametros))

    # --- respuesta y registro ------------------------------------------
    def _json(self, datos):
        self._responder(200, json.dumps(datos), "application/json; charset=utf-8")

    def _responder(self, codigo, cuerpo, tipo="text/plain; charset=utf-8"):
        datos = cuerpo if isinstance(cuerpo, bytes) else cuerpo.encode("utf-8")
        self.send_response(codigo)
        self.send_header("Content-Type", tipo)
        self.send_header("Content-Length", str(len(datos)))
        self.send_header("Access-Control-Allow-Origin", "*")
        self.end_headers()
        self.wfile.write(datos)
        self._anotar(codigo, datos)

    def _anotar(self, codigo, datos):
        # Bytes de la peticion: linea inicial + cabeceras + linea vacia + cuerpo.
        entrada = (len(self.raw_requestline)
                   + sum(len(f"{k}: {v}\r\n".encode()) for k, v in self.headers.items()) + 2
                   + len(getattr(self, "_cuerpo", b"")))
        ruta = re.sub(r"api_key=[^&]*", "api_key=***", self.path)   # la clave no va al registro
        linea = (f"{datetime.now(timezone.utc).isoformat(timespec='milliseconds')} {self.client_address[0]} "
                 f"{self.command} {ruta} -> {codigo} cuerpo={datos[:16].decode('utf-8', 'replace')!r} "
                 f"peticion={entrada}B respuesta={self.wfile.bytes}B")
        print(linea, flush=True)
        with open(self.canal.log, "a", encoding="utf-8") as f:
            f.write(linea + "\n")

    def log_message(self, *args):
        pass                                # _anotar() ya registra cada peticion


def crear_servidor(puerto, clave, periodo_minimo_s, carpeta=AQUI / "datos"):
    canal = Canal(clave, periodo_minimo_s, carpeta)
    manejador = type("ManejadorDelCanal", (Manejador,), {"canal": canal})
    return ThreadingHTTPServer(("0.0.0.0", puerto), manejador), canal


def main():
    p = argparse.ArgumentParser(description="Canal de datos con la API de ThingSpeak")
    p.add_argument("--puerto", type=int, default=8080)
    p.add_argument("--clave", default=None, help="clave de escritura (por defecto, una al azar)")
    p.add_argument("--periodo-minimo", type=float, default=15.0,
                   help="segundos minimos entre dos entradas (ThingSpeak gratuito: 15)")
    p.add_argument("--datos", type=Path, default=AQUI / "datos",
                   help="carpeta donde se guardan canal.csv y peticiones.log")
    a = p.parse_args()
    clave = a.clave or secrets.token_hex(8).upper()
    servidor, _ = crear_servidor(a.puerto, clave, a.periodo_minimo, a.datos)
    print(f"Canal {ID_CANAL} listo en http://0.0.0.0:{a.puerto}  (tablero: http://localhost:{a.puerto}/)")
    print(f"Clave de escritura: {clave}   (ponerla en menuconfig -> Monitoreo HTTP)")
    try:
        servidor.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
