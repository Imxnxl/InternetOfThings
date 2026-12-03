"""
test_servidor.py - Comprueba que el servidor responde como ThingSpeak.

    python -m unittest test_servidor.py      (desde servidor/)
"""
import json
import tempfile
import threading
import time
import unittest
import urllib.request
from pathlib import Path

from servidor import crear_servidor

CLAVE = "CLAVEPRUEBA"


class PruebasDelCanal(unittest.TestCase):
    def setUp(self):
        self.carpeta = tempfile.TemporaryDirectory()
        self.servidor, self.canal = crear_servidor(0, CLAVE, 0.3, Path(self.carpeta.name))
        self.base = f"http://127.0.0.1:{self.servidor.server_address[1]}"
        threading.Thread(target=self.servidor.serve_forever, daemon=True).start()

    def tearDown(self):
        self.servidor.shutdown()
        self.servidor.server_close()
        self.carpeta.cleanup()

    def pedir(self, ruta, datos=None):
        try:
            with urllib.request.urlopen(self.base + ruta, data=datos, timeout=3) as r:
                return r.status, r.read().decode()
        except urllib.error.HTTPError as e:
            return e.code, e.read().decode()

    def test_flujo_como_thingspeak(self):
        # clave incorrecta: 400 y "0"
        self.assertEqual(self.pedir("/update?api_key=MALA&field1=20"), (400, "0"))
        # primera entrada valida: numero 1
        self.assertEqual(self.pedir(f"/update?api_key={CLAVE}&field1=29.42&field2=-58&field3=265"), (200, "1"))
        # demasiado pronto: "0" y no se guarda
        self.assertEqual(self.pedir(f"/update?api_key={CLAVE}&field1=30"), (200, "0"))
        # valor que no es numero: "0"
        time.sleep(0.35)
        self.assertEqual(self.pedir(f"/update?api_key={CLAVE}&field1=abc"), (200, "0"))
        # POST con formulario en el cuerpo: entrada 2
        self.assertEqual(self.pedir("/update", f"api_key={CLAVE}&field1=31".encode()), (200, "2"))

        codigo, cuerpo = self.pedir("/channels/1/feeds.json?results=10")
        datos = json.loads(cuerpo)
        self.assertEqual(codigo, 200)
        self.assertEqual(datos["channel"]["last_entry_id"], 2)
        self.assertEqual([e["field1"] for e in datos["feeds"]], ["29.42", "31"])
        self.assertEqual(datos["feeds"][0]["field2"], "-58")

        # el CSV tiene cabecera + 2 entradas, y el registro no guarda la clave
        self.assertEqual(len(self.canal.csv.read_text(encoding="utf-8").splitlines()), 3)
        self.assertNotIn(CLAVE, self.canal.log.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
