#!/usr/bin/env python3
"""Genera las figuras del informe en docs/evidencias/.

- fig1: diagrama de secuencia de la conexion (scripts/diagramas/fig1_flujo_conexion.mmd, Mermaid).
- fig2 y fig3: salida real de `idf.py build` e `idf.py size` para el ESP32-C6.
- fig4: configuracion Wi-Fi que deja `idf.py menuconfig` en sdkconfig (SSID y clave ocultos).
- fig5: monitor serie de la ejecucion en el emulador QEMU (docs/evidencias/qemu_esp32_monitor.txt).

Uso:  python scripts/capturas.py
Requiere: pip install playwright  (usa el Chrome instalado: channel="chrome"; Mermaid se carga del CDN).
"""

import html
import re
from pathlib import Path

from playwright.sync_api import sync_playwright

CARPETA = Path(__file__).resolve().parent.parent
EVID = CARPETA / "docs" / "evidencias"
SDKCONFIG = CARPETA / "firmware" / "wifi_info" / "sdkconfig"
MERMAID = "https://cdn.jsdelivr.net/npm/mermaid@11.4.1/dist/mermaid.min.js"


def terminal(pagina, comando, texto, archivo):
    pagina.set_viewport_size({"width": 1100, "height": 300})
    pagina.set_content(
        '<html><body style="margin:0;background:#1e1e1e">'
        '<div style="background:#2d2d2d;color:#ddd;padding:8px 14px;font:600 13px Segoe UI">'
        f"{html.escape(comando)}</div>"
        '<pre style="margin:0;padding:14px;color:#ccc;font:13px/1.45 Consolas,monospace;white-space:pre-wrap">'
        f"{resaltar(texto)}</pre></body></html>")
    pagina.screenshot(path=str(EVID / archivo), full_page=True)


def resaltar(texto):
    """Colores como en idf.py monitor: I verde, W amarillo, E rojo; el bloque de la practica en blanco."""
    lineas = []
    for l in texto.splitlines():
        e = html.escape(l)
        if re.match(r"^I \(", l): e = f'<span style="color:#6a9955">{e}</span>'
        elif re.match(r"^W \(", l): e = f'<span style="color:#d7ba7d">{e}</span>'
        elif re.match(r"^E \(", l): e = f'<span style="color:#f48771">{e}</span>'
        elif re.match(r"^(\*{10}|Interfaz|MAC|IP |Net mask|Gateway|SSID|Canal|RSSI)", l):
            e = f'<b style="color:#fff">{e}</b>'
        lineas.append(e)
    return "\n".join(lineas)


def config_wifi():
    if not SDKCONFIG.exists():
        raise SystemExit("Falta firmware/wifi_info/sdkconfig: ejecute idf.py menuconfig o idf.py build primero")
    claves = re.compile(r"CONFIG_(IDF_TARGET|EXAMPLE_CONNECT_WIFI|EXAMPLE_WIFI_SSID|EXAMPLE_WIFI_PASSWORD|"
                        r"EXAMPLE_WIFI_CONN_MAX_RETRY|EXAMPLE_WIFI_SCAN_METHOD_\w+|EXAMPLE_WIFI_AUTH_\w+|"
                        r"EXAMPLE_CONNECT_ETHERNET|EXAMPLE_CONNECT_IPV6)\b")
    lineas = [l for l in SDKCONFIG.read_text(encoding="utf-8").splitlines() if claves.search(l)]
    # No publicar la red real: se muestran SSID y clave tapados si no son los de ejemplo
    lineas = [re.sub(r'(SSID|PASSWORD)="(?!myssid"|mypassword")[^"]*"', r'\1="********"', l) for l in lineas]
    return "\n".join(lineas)


def main():
    build = (EVID / "esp32c6_build.txt").read_text(encoding="utf-8").splitlines()
    build = "\n".join(build[:4] + ["..."] + [l for l in build[-16:] if l.strip()])
    size = (EVID / "esp32c6_size.txt").read_text(encoding="utf-8")
    monitor = (EVID / "qemu_esp32_monitor.txt").read_text(encoding="utf-8").splitlines()
    i = next(k for k, l in enumerate(monitor) if "Calling app_main" in l)
    monitor = "\n".join(monitor[:2] + ["..."] + monitor[i - 1:])

    with sync_playwright() as p:
        nav = p.chromium.launch(channel="chrome")
        pag = nav.new_page(viewport={"width": 1100, "height": 800}, device_scale_factor=1.5)
        fuente = (CARPETA / "scripts" / "diagramas" / "fig1_flujo_conexion.mmd").read_text(encoding="utf-8")
        pag.set_content(f'<html><body style="margin:0;background:#fff"><pre class="mermaid">{html.escape(fuente)}</pre>'
                        f'<script src="{MERMAID}"></script><script>mermaid.initialize({{startOnLoad:true,theme:"neutral",'
                        f'sequence:{{mirrorActors:false}}}});</script></body></html>')
        pag.wait_for_selector(".mermaid svg")
        pag.locator(".mermaid svg").screenshot(path=str(EVID / "fig1_flujo_conexion.png"))

        pag = nav.new_page(device_scale_factor=1)
        terminal(pag, r"PS ...\firmware\wifi_info> idf.py build", build, "fig2_esp32c6_build.png")
        terminal(pag, r"PS ...\firmware\wifi_info> idf.py size", size, "fig3_esp32c6_size.png")
        terminal(pag, r"firmware\wifi_info\sdkconfig  (Example Connection Configuration, escrito por idf.py menuconfig)",
                 config_wifi(), "fig4_menuconfig_sdkconfig.png")
        terminal(pag, "QEMU ESP32 (Ethernet emulada)  -  monitor serie", monitor, "fig5_qemu_monitor.png")
        nav.close()
    print("\n".join(sorted(f.name for f in EVID.glob("fig*.png"))))


if __name__ == "__main__":
    main()
