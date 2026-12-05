"""O_RTMk M1 — plantillas imprimibles a escala 1:1, generadas a partir del diseño exportado del CAD.

    python3 modelos/M1_minimo/fabricacion/generar_plantillas.py   →  plantillas_m1.pdf

Hoja 1: plantilla de montaje (plano del láser, A4 apaisado) para pegar en el panel.
Hoja 2: regla de la pantalla.  Hoja 3: plantilla de taladrado de la placa.
Imprimir al 100 % y comprobar la barra de control de 100 mm.
"""
import json
import os
import subprocess

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
from matplotlib.backends.backend_pdf import PdfPages  # noqa: E402
from matplotlib.patches import Circle, Polygon, Rectangle  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
M1 = os.path.dirname(HERE)
ROOT = os.path.dirname(os.path.dirname(M1))
BIN = os.path.join(ROOT, "engine", "cmake-build-release", "ortmk")
d = json.load(open(os.path.join(M1, "diseno.json"), encoding="utf-8"))
P = d.get("parametros", {})
MM = 1 / 25.4


def hoja(ancho, alto, x0, z0):
    """Figura del tamaño exacto del papel con 1 unidad = 1 mm; (x0, z0) es la esquina inferior izquierda."""
    fig = plt.figure(figsize=(ancho * MM, alto * MM))
    ax = fig.add_axes([0, 0, 1, 1])
    ax.set_xlim(x0, x0 + ancho)
    ax.set_ylim(z0, z0 + alto)
    ax.set_aspect("equal")
    ax.axis("off")
    return fig, ax


def barra(ax, x, z):
    ax.plot([x, x + 100], [z, z], "k", lw=1.2)
    for k in (0, 50, 100):
        ax.plot([x + k, x + k], [z - 1.5, z + 1.5], "k", lw=0.8)
    ax.text(x + 50, z + 2, "control de escala: esta barra mide 100 mm", ha="center", va="bottom", fontsize=6)


def solido(nombre):
    return next(s for s in d["solidos3d"] if s["nombre"] == nombre)


pdf = PdfPages(os.path.join(HERE, "plantillas_m1.pdf"))

# ---- hoja 1: montaje ----
px0, px1, pz0, pz1 = P.get("panel_x0", -100), P.get("panel_x1", 175), P.get("panel_z0", -110), P.get("panel_z1", 45)
W, H = 297, 210
fig, ax = hoja(W, H, (px0 + px1) / 2 - W / 2, (pz0 + pz1) / 2 - H / 2)
ax.add_patch(Rectangle((px0, pz0), px1 - px0, pz1 - pz0, fill=False, lw=0.8))
ax.text(px0 + 2, pz1 - 3, "O_RTMk M1 — plantilla de montaje 1:1 (cara delantera del panel, %.0f × %.0f mm)" % (px1 - px0, pz1 - pz0),
        fontsize=7, va="top", weight="bold")
# Abanico de referencia (sacarosa 20 %): solo como guía visual.
try:
    o = json.loads(subprocess.run([BIN, "optica", "--diseno", os.path.join(M1, "diseno.json"), "--muestra", "sacarosa:20",
                                   "--dibujar", "60", "--json"], capture_output=True, text=True, check=True).stdout)
    for r in o["rayos"]:
        p = np.array(r["puntos"])
        ax.plot(p[:, 0], p[:, 1], color="#e74c3c", lw=0.25, alpha=0.35)
except Exception:
    pass
orden = {"panel": 0, "soporte": 1, "base": 2, "prisma": 3, "muestra": 4, "termometro": 5, "varilla": 6, "laser": 7, "pantalla": 8}
for s in sorted(d["solidos3d"], key=lambda s: orden.get(s["rol"], 9)):
    if s["rol"] == "panel":
        continue
    rellenar = s["rol"] in ("soporte",)
    for poly in s["silueta_xz"]:
        ax.add_patch(Polygon(poly, closed=True, fc=s["color"] if rellenar else "none", ec="k", lw=0.6,
                             alpha=0.9 if rellenar else 1.0, hatch=None if rellenar else None))
etiquetas = {"Prisma": (0, -8), "Placa": (-24, 3), "Varilla": None, "Laser": None, "TacoPrisma": None, "SoporteLaser": None,
             "Termometro": (40, 3), "Muestra": (0, 2)}
for s in d["solidos3d"]:
    c = s["caja"]
    cx, cz = (c[0] + c[3]) / 2, (c[2] + c[5]) / 2
    txt = {"Placa": "placa (aluminio)", "Prisma": "prisma", "Muestra": "pocillo", "Termometro": "sonda", "Varilla": "varilla",
           "Laser": "láser", "SoporteLaser": "taco láser", "TacoPrisma": "taco", "TacoVarilla": "taco", "Pantalla": "pantalla"}.get(s["nombre"])
    if not txt:
        continue
    pos = {"Placa": (-22, 3), "Muestra": (0, 2), "Prisma": (0, -15), "Termometro": (42, 3), "Varilla": (cx - 2, cz + 5),
           "Laser": (cx, cz + 8), "SoporteLaser": (cx, cz - 11), "TacoPrisma": (9, -9), "TacoVarilla": (cx - 9, cz - 5),
           "Pantalla": (cx - 14, cz + 30)}[s["nombre"]]
    ax.text(*pos, txt, fontsize=5.5, ha="center", va="center", color="#333")
# Referencias: origen y línea z = 0.
ax.plot([-35, 35], [0, 0], color="#1f77b4", lw=0.5, ls="--")
ax.plot([0, 0], [-25, 9], color="#1f77b4", lw=0.5, ls="--")
ax.text(36, -0.5, "z = 0 (cara inferior de la placa)", fontsize=5, color="#1f77b4", va="top")
ax.text(0.8, 9, "x = 0", fontsize=5, color="#1f77b4")
# Salida del láser y regla.
L = d["laser"]
ax.plot(*L["origen"], "o", ms=2.5, color="#c0392b")
ax.text(L["origen"][0] - 1, L["origen"][1] - 9, "salida del haz", fontsize=5, ha="center")
S = d["pantalla"]
so, su = np.array(S["origen"]), np.array(S["direccion"])
nrm = np.array([-su[1], su[0]])
if np.dot(nrm, -so) < 0:
    nrm = -nrm
for k in range(0, int(S["longitud_mm"]) + 1, 10):
    q = so + su * k
    ax.plot(*zip(q, q + nrm * 2.5), "k", lw=0.5)
    ax.text(*(q - nrm * 3), str(k), fontsize=5, ha="center", va="center")
ax.text(*(so - nrm * 3 - su * 5), "0 de la regla", fontsize=5, ha="center")
barra(ax, px0 + 8, pz0 + 8)
ax.text(px1 - 3, pz0 + 4, "Tacos: relleno color madera. Pegar cada pieza sobre su silueta.", fontsize=5.5, ha="right")
pdf.savefig(fig)
plt.close(fig)

# ---- hoja 2: regla ----
W, H = 210, 297
fig, ax = hoja(W, H, 0, 0)
largo = S["longitud_mm"]
ax.text(105, 280, "O_RTMk M1 — regla de la pantalla (recortar por el borde exterior)", ha="center", fontsize=9, weight="bold")
ax.text(105, 272, "Pegar con el 0 en el extremo INFERIOR de la pantalla; la línea de la escala a 20 mm del canto que toca el panel.",
        ha="center", fontsize=7)
for copia, z in enumerate((225, 175, 125)):
    x0 = (W - largo) / 2
    ax.add_patch(Rectangle((x0 - 3, z - 2), largo + 6, 16, fill=False, lw=0.4, ls=":"))
    ax.plot([x0, x0 + largo], [z, z], "k", lw=0.6)
    for k in range(0, int(np.floor(largo)) + 1):
        h = 6 if k % 10 == 0 else (4 if k % 5 == 0 else 2.5)
        ax.plot([x0 + k, x0 + k], [z, z + h], "k", lw=0.35 if k % 5 else 0.6)
        if k % 10 == 0:
            ax.text(x0 + k, z + 7, str(k), ha="center", fontsize=6)
    ax.text(x0 - 1, z + 11.5, "copia %d" % (copia + 1), fontsize=5)
barra(ax, 55, 60)
pdf.savefig(fig)
plt.close(fig)

# ---- hoja 3: placa ----
fig, ax = hoja(210, 297, -105, -200)
A, Bp, E = P.get("ancho_placa", 60), P.get("prof_placa", 40), P.get("espesor_placa", 6)
Dw, ds, pw = P.get("diametro_pozo", 18), P.get("diametro_sonda", 3), P.get("pared_sonda", 2.5)
tip = Dw / 2 + pw
ax.text(0, 85, "O_RTMk M1 — placa de aluminio %.0f × %.0f × %.0f mm" % (A, Bp, E), ha="center", fontsize=9, weight="bold")
# Vista superior.
ax.text(-A / 2, Bp / 2 + 6, "Vista superior (pegar sobre la placa y granetear)", fontsize=7)
ax.add_patch(Rectangle((-A / 2, -Bp / 2), A, Bp, fill=False, lw=0.8))
ax.add_patch(Circle((0, 0), Dw / 2, fill=False, lw=0.8))
ax.plot([-3, 3], [0, 0], "k", lw=0.4)
ax.plot([0, 0], [-3, 3], "k", lw=0.4)
ax.text(0, -Dw / 2 - 4, "pocillo pasante Ø%.0f" % Dw, ha="center", fontsize=6)
ax.plot([tip, A / 2], [0, 0], "k--", lw=0.5)
ax.text(A / 2 + 2, 0, "taladro sonda Ø%.1f, ciego,\n%.1f mm de profundidad\n(desde la cara derecha)" % (ds + 0.2, A / 2 - tip),
        fontsize=6, va="center")
ax.text(-A / 2, -Bp / 2 - 5, "canto trasero (contra el panel)", fontsize=6)
# Vista lateral derecha.
z0 = -70
ax.text(-Bp / 2, z0 + E + 6, "Cara lateral derecha (%.0f × %.0f mm)" % (Bp, E), fontsize=7)
ax.add_patch(Rectangle((-Bp / 2, z0), Bp, E, fill=False, lw=0.8))
ax.add_patch(Circle((0, z0 + E / 2), (ds + 0.2) / 2, fill=False, lw=0.6))
ax.plot([-4, 4], [z0 + E / 2] * 2, "k", lw=0.3)
ax.text(0, z0 - 4, "centro del taladro a %.1f mm del borde inferior y centrado" % (E / 2), ha="center", fontsize=6)
# Sección.
z1 = -120
ax.text(-A / 2, z1 + E + 6, "Sección por el centro (vista frontal)", fontsize=7)
ax.add_patch(Rectangle((-A / 2, z1), A / 2 - Dw / 2, E, fc="#ddd", ec="k", lw=0.6))
ax.add_patch(Rectangle((Dw / 2, z1), A / 2 - Dw / 2, E, fc="#ddd", ec="k", lw=0.6))
ax.add_patch(Rectangle((tip, z1 + E / 2 - (ds + 0.2) / 2), A / 2 - tip, ds + 0.2, fc="white", ec="k", lw=0.5))
ax.text(0, z1 + E / 2, "pocillo", ha="center", va="center", fontsize=6)
barra(ax, -50, -180)
pdf.savefig(fig)
plt.close(fig)
pdf.close()
print("plantillas →", os.path.join(HERE, "plantillas_m1.pdf"))
