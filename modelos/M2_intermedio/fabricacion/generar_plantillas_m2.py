"""O_RTMk M2 — plantillas imprimibles a escala 1:1, generadas a partir del diseño exportado del CAD.

    python3 modelos/M2_intermedio/fabricacion/generar_plantillas_m2.py   →  plantillas_m2.pdf
    python3 modelos/M2_intermedio/fabricacion/generar_plantillas_m2.py modelos/M2_sin_peltier
                                                     →  modelos/M2_sin_peltier/fabricacion/plantillas_m2_sin_peltier.pdf

Hoja 1: plantilla del panel (A4 apaisado): silueta de cada pieza vista de frente, tacos en color madera,
        taladros de los separadores de la electrónica y recorrido de cada cable con su número.
Hoja 2: plantilla de taladrado de la placa (vista superior y lateral) y recorte de las mejillas.
Hoja 3: tabla de cableado (A4 vertical).
Imprimir al 100 % y comprobar la barra de control de 100 mm.
"""
import json
import os
import re
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.backends.backend_pdf import PdfPages  # noqa: E402
from matplotlib.collections import PolyCollection  # noqa: E402
from matplotlib.colors import to_rgb  # noqa: E402
from matplotlib.patches import Circle, Polygon, Rectangle  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
M2 = os.path.dirname(HERE)
if len(sys.argv) > 1:  # otra carpeta de modelo con el mismo CAD (M2 sin Peltier)
    M2 = os.path.abspath(sys.argv[1])
    HERE = os.path.join(M2, "fabricacion")
    os.makedirs(HERE, exist_ok=True)
d = json.load(open(os.path.join(M2, "diseno.json"), encoding="utf-8"))
E = json.load(open(os.path.join(M2, "electronica.json"), encoding="utf-8"))
P = d.get("parametros", {})
TITULO = "O_RTMk " + d.get("modelo", "M2").replace("_intermedio", "").replace("_sin_peltier", " sin Peltier")
CON_PELTIER = "lado_peltier" in P
SOL = d["solidos3d"]
MM = 1 / 25.4
MADERA = "#d9b98a"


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
    for t in (0, 50, 100):
        ax.plot([x + t, x + t], [z - 1.5, z + 1.5], "k", lw=0.8)
    ax.text(x + 50, z + 2.5, "barra de control: 100 mm exactos", ha="center", fontsize=6)


def proyeccion(s):
    """Triángulos de la malla proyectados en el plano XZ (vista frontal)."""
    v = s["vertices"]
    return [[(v[i][0], v[i][2]) for i in t] for t in s["triangulos"]]


def caja_grupo(g):
    cs = [s["caja"] for s in SOL if s.get("grupo", s["nombre"]) == g]
    return (min(c[0] for c in cs), min(c[2] for c in cs), max(c[3] for c in cs), max(c[5] for c in cs))


def claro(color, f=0.55):
    r, g, b = to_rgb(color)
    return (r + (1 - r) * f, g + (1 - g) * f, b + (1 - b) * f)


pan = next(s for s in SOL if s["rol"] == "panel")["caja"]
px0, pz0, px1, pz1 = pan[0], pan[2], pan[3], pan[5]
pdf_path = os.path.join(HERE, "plantillas_m2.pdf" if CON_PELTIER else "plantillas_m2_sin_peltier.pdf")
with PdfPages(pdf_path) as pdf:
    # ---------------- Hoja 1: panel ----------------
    W, H = 297, 210
    cx, cz = (px0 + px1) / 2, (pz0 + pz1) / 2
    fig, ax = hoja(W, H, cx - W / 2, cz - H / 2 - 8)
    ax.add_patch(Rectangle((px0, pz0), px1 - px0, pz1 - pz0, fill=False, lw=0.8))
    ax.text(px0, pz1 + 2, TITULO + " — plantilla del panel (cara delantera, escala 1:1). Panel de DM de %.0f × %.0f × %.0f mm"
            % (px1 - px0, pz1 - pz0, P.get("espesor_panel", 6)), fontsize=7, fontweight="bold")
    orden = {"soporte": 0, "electronica": 1}
    for s in sorted(SOL, key=lambda s: orden.get(s["rol"], 2)):
        if s["rol"] in ("panel", "cable"):
            continue
        fc = MADERA if s["rol"] == "soporte" else claro(s["color"], 0.6 if s["rol"] == "electronica" else 0.45)
        ax.add_collection(PolyCollection(proyeccion(s), facecolors=[fc], edgecolors="none", alpha=0.9 if s["rol"] == "soporte" else 0.55))
    # Contorno de cada componente y su nombre.
    vistos = set()
    etq = {"Prisma": "prisma", "Placa": "placa", "Laser": "láser", "TacoPrisma": "taco",
           "TacoVarilla": "taco", "PlacaSensor": "sensor", "SoporteSensor": "taco", "Disipador": "disipador", "Ventilador": "ventilador",
           "ESP32": "ESP32", "PuenteH": "puente H", "Regulador5V": "regulador 5 V", "PlacaConexiones": "placa de conexiones",
           "Entrada12V": "12 V", "MotorVibracion": "motor"}
    for s in SOL:
        g = s.get("grupo", s["nombre"])
        if g in vistos or g not in etq:
            continue
        vistos.add(g)
        x0, z0, x1, z1 = caja_grupo(g)
        if s["rol"] in ("electronica",) or g in ("Entrada12V",):
            ax.add_patch(Rectangle((x0, z0), x1 - x0, z1 - z0, fill=False, lw=0.5, ls="--", ec="0.3"))
        ax.text((x0 + x1) / 2, (z0 + z1) / 2, etq[g], ha="center", va="center", fontsize=5, color="0.15")
    # Taladros de los separadores (Ø3,2) en las esquinas de cada placa.
    for s in SOL:
        if s["nombre"].endswith("_PCB"):
            x0, _, z0, x1, _, z1 = s["caja"]
            for xx in (x0 + 2.5, x1 - 2.5):
                for zz in (z0 + 2.5, z1 - 2.5):
                    ax.add_patch(Circle((xx, zz), 1.6, fill=False, lw=0.6))
                    ax.plot([xx - 2.4, xx + 2.4], [zz, zz], "k", lw=0.3)
                    ax.plot([xx, xx], [zz - 2.4, zz + 2.4], "k", lw=0.3)
    # Cables con su número.
    for s in SOL:
        if s["rol"] != "cable" or not s["nombre"].startswith("Cable_"):
            continue
        ax.add_collection(PolyCollection(proyeccion(s), facecolors=[s["color"]], edgecolors="none", alpha=0.85))
        v = s["vertices"]
        k = len(v) // 3
        n = int(s["nombre"].split("_")[1])
        ax.text(v[k][0], v[k][2], str(n), fontsize=4.5, ha="center", va="center",
                bbox=dict(boxstyle="circle,pad=0.12", fc="white", ec=s["color"], lw=0.5))
    ax.text(px1, pz0 - 20, "Relleno madera: tacos (pegar sobre su silueta). Cruces: taladros Ø3,2 de los separadores. "
            "Números: cables de la hoja 3.", fontsize=5.5, ha="right")
    barra(ax, px1 - 100, pz1 + 8)
    pdf.savefig(fig)
    plt.close(fig)

    # ---------------- Hoja 2: placa y mejillas ----------------
    W, H = 210, 297
    fig, ax = hoja(W, H, 0, 0)
    ax.text(10, 285, TITULO + " — taladrado de la placa y recorte de las mejillas (escala 1:1)", fontsize=8, fontweight="bold")
    ap, pp, ep = P["ancho_placa"], P["prof_placa"], P["espesor_placa"]
    dz = P["diametro_pozo"]
    # Vista superior (x hacia la derecha, y hacia arriba = hacia el frente).
    ox, oy = 105, 225
    ax.add_patch(Rectangle((ox - ap / 2, oy - pp / 2), ap, pp, fill=False, lw=0.9))
    ax.add_patch(Circle((ox, oy), dz / 2, fill=False, lw=0.9))
    ax.plot([ox - 4, ox + 4], [oy, oy], "k", lw=0.4)
    ax.plot([ox, ox], [oy - 4, oy + 4], "k", lw=0.4)
    ax.text(ox, oy - dz / 2 - 3, "pocillo pasante Ø%.0f" % dz, ha="center", fontsize=6)
    if CON_PELTIER:
        xpel, lpel = P["x_peltier"], P["lado_peltier"]
        ax.add_patch(Rectangle((ox + xpel, oy - lpel / 2), lpel, lpel, fill=False, lw=0.6, ls="--"))
        ax.text(ox + xpel + lpel / 2, oy, "Peltier\n(pasta)", ha="center", va="center", fontsize=5.5)
    wm = P.get("ancho_mejilla", 16)
    for sy in (1, -1):
        yy = oy + sy * (P["prof_prisma"] / 2 + (pp / 2 - P["prof_prisma"] / 2) / 2)
        for sx in (-1, 1):
            ax.add_patch(Circle((ox + sx * wm * 0.3, yy), 1.35, fill=False, lw=0.7))
            ax.plot([ox + sx * wm * 0.3 - 2.5, ox + sx * wm * 0.3 + 2.5], [yy, yy], "k", lw=0.3)
    ax.text(ox, oy + pp / 2 + 3, "Vista superior (%.0f × %.0f mm). Taladros Ø2,7 pasantes para los tornillos M2,5 de las pestañas de las mejillas"
            % (ap, pp), ha="center", fontsize=5.5)
    # Vista lateral derecha (taladro de la NTC).
    tip = dz / 2 + P["pared_sonda"]
    oz = 150
    ax.add_patch(Rectangle((ox - ap / 2, oz), ap, ep, fill=False, lw=0.9))
    ax.plot([ox + tip, ox + ap / 2], [oz + ep / 2, oz + ep / 2], "k--", lw=0.6)
    ax.add_patch(Rectangle((ox - dz / 2, oz), dz, ep, fill=False, lw=0.4, ls=":"))
    ax.text(ox, oz - 4, "Vista frontal: taladro ciego Ø%.1f a media altura (%.0f mm) desde el canto derecho, %.0f mm de profundidad;"
            " la punta queda a %.0f mm del pocillo" % (P["diametro_sonda"] + 0.2, ep / 2, ap / 2 - tip, P["pared_sonda"]), ha="center", fontsize=5.5)
    # Mejillas (2 iguales): trapecio recortado del triángulo del prisma.
    a = P["lado_prisma"]
    hgt = a * 3 ** 0.5 / 2
    zc8 = -hgt * (a / 2 - wm / 2) / (a / 2)
    poly = [(-wm / 2, 0), (wm / 2, 0), (wm / 2, zc8), (0, -hgt), (-wm / 2, zc8)]
    for k, mx in enumerate((60, 150)):
        ax.add_patch(Polygon([(mx + x, 110 + z) for x, z in poly], closed=True, fill=False, lw=0.9))
        ax.add_patch(Rectangle((mx - wm / 2, 115), wm, 3, fill=False, lw=0.7))
        ax.text(mx, 121, "pestaña %.0f × %.1f × 3 mm" % (wm, pp / 2 - P["prof_prisma"] / 2), ha="center", fontsize=5)
        ax.text(mx, 110 - hgt - 4, "mejilla %s (aluminio de %.0f mm)" % (("delantera", "trasera")[k], P.get("espesor_mejilla", 3)),
                ha="center", fontsize=6)
    ax.text(105, 70, "Cortar dos mejillas con sierra de marquetería para metal y limar. Pegar la pestaña a su canto superior con\n"
            "epoxi (o atornillarla) y roscar M2,5 en la pestaña. El canto superior de la mejilla queda a ras de la cara de medida.",
            ha="center", fontsize=6)
    barra(ax, 55, 30)
    pdf.savefig(fig)
    plt.close(fig)

    # ---------------- Hoja 3: tabla de cableado ----------------
    fig, ax = hoja(210, 297, 0, 0)
    ax.text(12, 285, TITULO + " — tabla de cableado", fontsize=10, fontweight="bold")
    ax.text(12, 279, "Compruebe con el polímetro, ANTES de conectar el ESP32, que el regulador da 5,0 V y que no hay cortocircuito "
            "entre 12 V, 5 V y GND." if CON_PELTIER else
            "Compruebe con el polímetro, ANTES de conectar el USB, que no hay cortocircuito entre 5V, 3V3 y GND en la placa de conexiones.",
            fontsize=6)
    comp = {c["id"]: re.sub(r" \(.*\)", "", c["nombre"]) for c in E["componentes"] + E.get("externos", [])}
    y = 270
    for col, txt in ((12, "Nº"), (20, "Color"), (34, "De"), (82, "A"), (130, "Señal")):
        ax.text(col, y, txt, fontsize=6.5, fontweight="bold")
    y -= 3
    ax.plot([12, 198], [y, y], "k", lw=0.5)
    for i, c in enumerate(E["conexiones"], start=1):
        y -= 6
        ax.text(12, y, str(i), fontsize=6.5)
        ax.add_patch(Rectangle((20, y - 0.5), 10, 3, fc=c["color"], ec="k", lw=0.3))
        ax.text(34, y, comp.get(c["de"], c["de"])[:34], fontsize=6)
        ax.text(82, y, comp.get(c["a"], c["a"])[:34], fontsize=6)
        ax.text(130, y, c["senal"], fontsize=6)
        y -= 4
        ax.text(34, y, c["explicacion"][:150], fontsize=5, color="0.3")
    y -= 10
    ax.text(12, y, "Pines del ESP32", fontsize=8, fontweight="bold")
    esp = next(c for c in E["componentes"] if c["id"] == "ESP32")
    for p in esp["pines"]:
        y -= 5
        ax.text(16, y, "• " + p, fontsize=6.5)
    pdf.savefig(fig)
    plt.close(fig)
print("plantillas: %s (3 hojas)" % pdf_path)
