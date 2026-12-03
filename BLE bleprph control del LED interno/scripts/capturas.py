#!/usr/bin/env python3
"""Genera las figuras del informe en docs/evidencias/.

- fig1 y fig2: la salida real de `idf.py build` e `idf.py size` (docs/evidencias/bleprph_*.txt)
  dibujada como una terminal.
- fig3 a fig11: capturas del simulador (simulacion/index.html) recorriendo la práctica:
  arranque, escaneo, conexión, LED 01/02/03/00 y botón BOOT con Notify activo.

Uso:  python scripts/capturas.py
Requiere: pip install playwright  (usa el Chrome instalado: channel="chrome").
"""

import html
from pathlib import Path

from playwright.sync_api import sync_playwright

CARPETA = Path(__file__).resolve().parent.parent
EVID = CARPETA / "docs" / "evidencias"
SIM = (CARPETA / "simulacion" / "index.html").as_uri()
RECORTE = {"x": 60, "y": 250, "width": 1160, "height": 1000}  # placa + celular + monitor serie


def terminal(pagina, comando, texto, archivo):
    pagina.set_viewport_size({"width": 1100, "height": 400})
    pagina.set_content(
        '<html><body style="margin:0;background:#1e1e1e">'
        f'<div style="background:#2d2d2d;color:#ddd;padding:8px 14px;font:600 13px Segoe UI">'
        f"PS ...\\firmware\\bleprph&gt; {html.escape(comando)}</div>"
        '<pre style="margin:0;padding:14px;color:#ccc;font:13px/1.45 Consolas,monospace;white-space:pre-wrap">'
        f"{html.escape(texto)}</pre></body></html>")
    pagina.screenshot(path=str(EVID / archivo), full_page=True)


def main():
    build = (EVID / "bleprph_build.txt").read_text(encoding="utf-8").splitlines()
    build = "\n".join(build[:4] + ["..."] + build[-16:])
    size = (EVID / "bleprph_size.txt").read_text(encoding="utf-8")

    with sync_playwright() as p:
        nav = p.chromium.launch(channel="chrome")
        pag = nav.new_page()
        terminal(pag, "idf.py build", build, "fig1_compilacion_build.png")
        terminal(pag, "idf.py size", size, "fig2_compilacion_size.png")

        pag = nav.new_page(viewport={"width": 1280, "height": 900})
        pag.goto(SIM)
        pag.wait_for_timeout(1500)

        def captura(nombre):
            pag.wait_for_timeout(350)
            pag.screenshot(path=str(EVID / nombre), full_page=True, clip=RECORTE)

        pag.click("#usb"); pag.wait_for_timeout(1300); captura("fig3_sim_arranque.png")
        pag.click("#scanBtn"); pag.wait_for_timeout(1300); captura("fig4_sim_escaneo.png")
        pag.click("#cn"); captura("fig5_sim_conectado.png")
        for n, (valor, color) in enumerate([(1, "azul"), (2, "verde"), (3, "rojo"), (0, "apagado")], start=6):
            pag.click(f'.chips button[data-v="{valor}"]')
            captura(f"fig{n}_sim_led_{valor:02d}_{color}.png")
        pag.click("#sb")  # activar Notify
        caja = pag.locator("#bootcap").bounding_box()
        pag.mouse.move(caja["x"] + caja["width"] / 2, caja["y"] + caja["height"] / 2)
        pag.mouse.down(); pag.wait_for_timeout(300); captura("fig10_sim_boot_presionado.png")
        pag.mouse.up(); pag.wait_for_timeout(300); captura("fig11_sim_boot_suelto.png")
        nav.close()
    print("\n".join(sorted(f.name for f in EVID.glob("fig*.png"))))


if __name__ == "__main__":
    main()
