#!/usr/bin/env python3
"""Captura las líneas DATA {...} que imprime el coordinador y las guarda en CSV.

Uso:
  python scripts/serial_monitor.py --port COM5 [--baud 115200] [--csv datos_zigbee.csv]
  python scripts/serial_monitor.py --file monitor.log [--csv datos_zigbee.csv]
  python scripts/serial_monitor.py --selftest

Con --port también muestra en pantalla todo lo que llega (sirve como monitor).
Requiere pyserial (ya viene en el entorno Python de ESP-IDF): pip install pyserial
"""

import argparse
import csv
import json
import re
import sys
from datetime import datetime
from pathlib import Path

FIELDS = ["host_time", "src", "role", "temp", "hum", "rssi"]
DATA_RE = re.compile(r"DATA (\{.*\})")


def parse_line(line):
    """Devuelve los campos de una línea DATA, o None si la línea no trae datos válidos."""
    match = DATA_RE.search(line)
    if not match:
        return None
    try:
        data = json.loads(match.group(1))
    except json.JSONDecodeError:
        return None
    return {key: data.get(key) for key in FIELDS[1:]}


def open_csv(path):
    is_new = not path.exists() or path.stat().st_size == 0
    handle = path.open("a", newline="", encoding="utf-8")
    writer = csv.DictWriter(handle, fieldnames=FIELDS)
    if is_new:
        writer.writeheader()
    return handle, writer


def from_file(log_path, csv_path):
    handle, writer = open_csv(csv_path)
    rows = 0
    with handle, log_path.open(encoding="utf-8", errors="replace") as log:
        for line in log:
            row = parse_line(line)
            if row:
                writer.writerow({"host_time": "", **row})  # el log guardado no trae hora del host
                rows += 1
    print(f"{rows} lecturas guardadas en {csv_path}")


def from_serial(port, baud, csv_path):
    import serial  # pyserial

    ser = serial.Serial()
    ser.port = port
    ser.baudrate = baud
    ser.timeout = 1
    ser.dtr = False  # no reiniciar la placa al abrir el puerto
    ser.rts = False
    ser.open()
    handle, writer = open_csv(csv_path)
    print(f"Escuchando {port} a {baud} baudios; guardando en {csv_path} (Ctrl+C para salir)")
    try:
        with handle, ser:
            while True:
                line = ser.readline().decode("utf-8", errors="replace").rstrip()
                if not line:
                    continue
                print(line)
                row = parse_line(line)
                if row:
                    writer.writerow({"host_time": datetime.now().isoformat(timespec="seconds"), **row})
                    handle.flush()
    except KeyboardInterrupt:
        print("\nCaptura terminada")


def selftest():
    row = parse_line('DATA {"src":"0x1a2b","role":"ZR","temp":24.50,"hum":41.20,"rssi":-45}')
    assert row == {"src": "0x1a2b", "role": "ZR", "temp": 24.5, "hum": 41.2, "rssi": -45}, row
    assert parse_line("I (1234) COORDINATOR: Red formada: PAN ID 0x1a2b") is None
    assert parse_line('DATA {"src":"0x1a2b","temp":') is None  # línea cortada
    print("selftest OK")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--port", help="puerto serie del coordinador, p. ej. COM5")
    source.add_argument("--file", type=Path, help="log guardado del monitor serie")
    source.add_argument("--selftest", action="store_true", help="prueba el parser sin hardware")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--csv", type=Path, default=Path("datos_zigbee.csv"))
    args = parser.parse_args()

    if args.selftest:
        selftest()
    elif args.file:
        from_file(args.file, args.csv)
    else:
        from_serial(args.port, args.baud, args.csv)


if __name__ == "__main__":
    sys.exit(main())
