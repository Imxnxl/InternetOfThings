#!/usr/bin/env python3
"""Genera el informe en Word a partir de docs/INFORME_TECNICO.md con pandoc.

Uso:
  python scripts/informe_a_docx.py                                 # version publicada
  python scripts/informe_a_docx.py --portada docs/portada.yaml     # version de entrega

La version de entrega agrega a la portada los datos de docs/portada.yaml (autores y fecha),
que no se suben al repositorio. Requiere pandoc (winget install JohnMacFarlane.Pandoc).
Al abrir el .docx en Word, actualice el indice: clic derecho sobre el -> Actualizar campo.
"""

import argparse
import os
import re
import shutil
import subprocess
from pathlib import Path

CARPETA = Path(__file__).resolve().parent.parent
DOCS = CARPETA / "docs"
PLANTILLA = CARPETA / "scripts" / "referencia.docx"  # plantilla de pandoc con el indice en pagina nueva
SALIDA = "Informe_tecnico_ESP32_Conexiones_WIFI"
ANCHOS = {"fig3_esp32c6_size.png": "80%", "fig4_menuconfig_sdkconfig.png": "85%"}  # las demas ocupan el ancho de pagina
SALTO_DE_PAGINA = '```{=openxml}\n<w:p><w:r><w:br w:type="page"/></w:r></w:p>\n```'


def preparar(md):
    """Pasa el .md de GitHub al formato de pandoc: titulo, subtitulo y resumen como metadatos,
    secciones un nivel arriba (## 1. -> # 1.) y un salto de pagina despues del indice."""
    encabezado, cuerpo = md.split("\n---\n", 1)
    titulo = re.search(r"^# (.+)$", encabezado, re.M).group(1)
    subtitulo = re.search(r"^## (.+)$", encabezado, re.M).group(1)
    resumen = "\n".join(l for l in encabezado.splitlines() if not l.startswith("#")).strip()  # conserva los parrafos

    lineas, en_codigo = [], False
    for linea in cuerpo.split("\n"):
        if linea.startswith("```"):
            en_codigo = not en_codigo
        if not en_codigo and re.match(r"^##+ ", linea):
            linea = linea[1:]
        lineas.append(linea)
    cuerpo = "\n".join(lineas)
    for imagen, ancho in ANCHOS.items():
        cuerpo = cuerpo.replace(f"(evidencias/{imagen})", f"(evidencias/{imagen}){{width={ancho}}}")

    resumen_yaml = "\n".join("  " + l for l in resumen.splitlines())
    meta = f'---\ntitle: "{titulo}"\nsubtitle: "{subtitulo}"\nabstract: |\n{resumen_yaml}\nlang: es-MX\ntoc-title: "Índice"\n---\n'
    return meta + "\n" + SALTO_DE_PAGINA + "\n" + cuerpo


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--portada", type=Path, help="YAML con autores y fecha (version de entrega)")
    args = parser.parse_args()

    texto = preparar((DOCS / "INFORME_TECNICO.md").read_text(encoding="utf-8"))
    assert "\n# 1. Introducción y objetivo" in texto and "\n# Referencias" in texto, "no se reconocio la estructura del informe"

    pandoc = shutil.which("pandoc") or str(Path(os.environ.get("LOCALAPPDATA", "")) / "Pandoc" / "pandoc.exe")
    salida = DOCS / (SALIDA + ("_entrega" if args.portada else "") + ".docx")
    extra = ["--metadata-file", str(args.portada.resolve())] if args.portada else []
    subprocess.run([pandoc, "-f", "markdown", "-o", str(salida), "--toc", f"--reference-doc={PLANTILLA}", *extra],
                   input=texto, text=True, encoding="utf-8", cwd=DOCS, check=True)  # cwd: rutas de las figuras
    print(f"Generado {salida.relative_to(CARPETA)}")


if __name__ == "__main__":
    main()
