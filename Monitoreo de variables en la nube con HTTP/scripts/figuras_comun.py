"""
figuras_comun.py - Estilo comun a las figuras del informe (copiado de la practica de MQTT).

Paleta y reglas de la guia de visualizacion de datos que siguen los informes
anteriores del repositorio: marcas finas, rejilla discreta, texto siempre con
tinta (nunca con el color de la serie) y una sola serie en azul.
"""
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

RAIZ = Path(__file__).resolve().parent.parent
EVID = RAIZ / "docs" / "evidencias"
EVID.mkdir(parents=True, exist_ok=True)

# --- Paleta (modo claro) ---------------------------------------------------
SUPERFICIE = "#fcfcfb"
PAGINA = "#ffffff"
TINTA = "#0b0b0b"
TINTA_2 = "#52514e"
TENUE = "#898781"
REJILLA = "#e1e0d9"
EJE = "#c3c2b7"
SERIE_1 = "#2a78d6"
LAVADO_1 = "#2a78d61a"       # la serie al 10 %, para areas
DPI = 200

plt.rcParams.update({
    "font.family": ["Segoe UI", "DejaVu Sans", "sans-serif"],
    "font.size": 10,
    "figure.facecolor": PAGINA,
    "axes.facecolor": SUPERFICIE,
    "axes.edgecolor": EJE,
    "axes.labelcolor": TINTA_2,
    "axes.titlecolor": TINTA,
    "axes.linewidth": 0.8,
    "axes.grid": True,
    "grid.color": REJILLA,
    "grid.linewidth": 0.7,
    "grid.linestyle": "-",
    "xtick.color": TENUE,
    "ytick.color": TENUE,
    "xtick.labelcolor": TINTA_2,
    "ytick.labelcolor": TINTA_2,
    "legend.frameon": False,
})


def estilo(ax):
    """Sin marco arriba ni a la derecha; rejilla por debajo de los datos."""
    for lado in ("top", "right"):
        ax.spines[lado].set_visible(False)
    ax.tick_params(length=0)
    ax.set_axisbelow(True)


def guardar(fig, nombre):
    ruta = EVID / nombre
    fig.savefig(ruta, dpi=DPI, bbox_inches="tight", facecolor=PAGINA)
    plt.close(fig)
    print("figura:", ruta.relative_to(RAIZ))


