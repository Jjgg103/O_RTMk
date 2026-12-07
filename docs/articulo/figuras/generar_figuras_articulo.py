#!/usr/bin/env python3
"""Figuras propias del artículo (las demás se toman de los documentos de cada modelo).

Uso, desde la raíz del repositorio (tarda ~1 min por la simulación de la celda):
    python3 docs/articulo/figuras/generar_figuras_articulo.py
Escribe: art_celda_regiones.pdf, art_celda.pdf, art_coste_precision.pdf, art_ultra_3d.pdf
"""
import json
import os
import subprocess
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.patches import Rectangle  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "modelos", "comun"))
from figuras3d import dibujar3d  # noqa: E402

BIN = os.path.join(ROOT, "engine", "cmake-build-release", "ortmk")
ULTRA = os.path.join(ROOT, "modelos", "M3_ultra")
plt.rcParams.update({"font.size": 9, "figure.dpi": 150, "axes.grid": True, "grid.alpha": 0.3})


def run(*args):
    r = subprocess.run([BIN, *args, "--json"], capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(r.stderr)
    return json.loads(r.stdout)


def guardar(fig, nombre):
    fig.tight_layout()
    fig.savefig(os.path.join(HERE, nombre), bbox_inches="tight")
    plt.close(fig)


# 1) Regiones de la celda de cilindros concéntricos (sección r–z, como las ve el motor).
celda = json.load(open(os.path.join(ULTRA, "celda.json"), encoding="utf-8"))
colores = {"aislante": "#e8e3d3", "exterior": "#b8bec8", "frio": "#7fa7d9", "gas": "#f4f8ff", "interior": "#d9905a",
           "banda": "#222222", "muestra": "#3b7dd8", "prisma": "#a8dcef", "soporte": "#c9b38a", "ventana": "#cfefff",
           "tapa": "#9aa3ad", "membrana": "#8a5a9e"}
fig, ax = plt.subplots(figsize=(6.4, 4.4))
vistos = set()
for reg in celda["regiones"]:
    r0, r1 = reg["r_mm"]
    z0, z1 = reg["z_mm"]
    c = colores.get(reg["rol"], "#dddddd")
    for signo in (1, -1):  # se dibuja la sección completa (espejo en r)
        x0 = r0 if signo > 0 else -r1
        lab = None
        if signo > 0 and reg["rol"] not in vistos:
            lab = f'{reg["rol"]} ({reg["material"]})' if reg.get("material") else reg["rol"]
            vistos.add(reg["rol"])
        ax.add_patch(Rectangle((x0, z0), r1 - r0, z1 - z0, facecolor=c, edgecolor="#555555", lw=0.3, label=lab))
ax.set_xlim(-16, 16)
ax.set_ylim(min(r["z_mm"][0] for r in celda["regiones"]) - 1, max(r["z_mm"][1] for r in celda["regiones"]) + 1)
ax.set_aspect("equal")
ax.set_xlabel("r (mm)  (sección completa: el modelo usa r ≥ 0)")
ax.set_ylabel("z (mm)")
ax.set_title("Celda del M3 ultra: regiones de celda.json (las posteriores tapan a las anteriores)", fontsize=9)
ax.legend(fontsize=7, loc="center left", bbox_to_anchor=(1.01, 0.5))
ax.grid(False)
guardar(fig, "art_celda_regiones.pdf")

# 2) Simulación de la celda: temperaturas, control, presión y error de la medida.
j = run("celda", "--celda", os.path.join(ULTRA, "celda.json"), "--sin-instantaneas")
t = j["t_s"]
s = j["series"]
fig, axs = plt.subplots(2, 2, figsize=(7.2, 5.4), sharex=True)
a = axs[0][0]
a.plot(t, s["T_lectura_interior"], label="termistor interior", color="#d62728")
a.plot(t, s["T_contacto"], label="muestra sobre el prisma", color="#2ca02c")
a.plot(t, s["T_exterior"], label="cilindro exterior", color="#9467bd")
a.set_ylabel("°C")
a.set_ylim(17, 21)
a.legend(fontsize=7)
a.set_title("Temperaturas", fontsize=9)
a = axs[0][1]
a.plot(t, [1000 * x for x in s["laser_W"]], label="láser (mW ópticos)", color="#d62728")
a.plot(t, [1000 * x for x in s["peltier_W"]], label="Peltier: calor al cilindro (mW)", color="#1f77b4")
a.set_ylabel("mW")
a.legend(fontsize=7)
a.set_title("Control: el láser calienta, la Peltier enfría", fontsize=9)
a = axs[1][0]
p0 = s["P_lectura_hPa"][0]
a.plot(t, [x - p0 for x in s["P_lectura_hPa"]], label="presión de la muestra − inicial (hPa)", color="#17becf")
a.plot(t, s["piezo_mV"], label="piezoeléctricos (mV)", color="#bcbd22", lw=0.6)
a.set_xlabel("t (s)")
a.legend(fontsize=7)
a.set_title("Presión de la muestra encerrada", fontsize=9)
a = axs[1][1]
a.semilogy(t, [max(abs(x), 1e-5) for x in s["error_brix"]], color="#d62728")
a.axhline(0.005, color="k", ls="--", lw=0.7)
a.set_xlabel("t (s)")
a.set_ylabel("|error| (°Bx)")
a.set_title("Error si se midiera en ese instante", fontsize=9)
guardar(fig, "art_celda.pdf")
res = {"celda": j["resumen"], "piezo": j.get("piezo_detecciones", [])}

# 3) Coste frente a incertidumbre de los modelos.
comp = json.load(open(os.path.join(ROOT, "modelos", "comparativa_costes.json"), encoding="utf-8"))
fig, ax = plt.subplots(figsize=(6.0, 3.8))
for m in comp["modelos"]:
    U = m["U_brix_k2"]
    ax.plot([m["coste_min"], m["coste_max"]], [U, U], color="#1f77b4", lw=3, alpha=0.5)
    ax.plot(m["coste_tipico"], U, "o", color="#1f77b4")
    nombre = {"M1_minimo": "M1 mínimo", "M2_intermedio": "M2 completo", "M2_sin_peltier": "M2 sin Peltier",
              "M3_completo": "M3 completo", "M3_ultra": "M3 ultra"}.get(m["modelo"], m["nombre"])
    dx, dy, ha = (-8, 8, "right") if nombre == "M2 sin Peltier" else ((8, -12, "left") if nombre == "M2 completo" else (6, 6, "left"))
    ax.annotate(nombre, (m["coste_tipico"], U), textcoords="offset points", xytext=(dx, dy), fontsize=7.5, ha=ha)
ax.set_xscale("log")
ax.set_yscale("log")
ax.set_xlabel("coste de las piezas (€; barra: mínimo–máximo, punto: típico)")
ax.set_ylabel("U(k = 2), sacarosa al 20 % (°Bx)")
ax.set_title("Coste y precisión de los modelos (estimaciones de diciembre de 2026)", fontsize=9)
guardar(fig, "art_coste_precision.pdf")

# 4) M3 ultra en 3D, con los colores del CAD.
d = json.load(open(os.path.join(ULTRA, "diseno.json"), encoding="utf-8"))
fig = plt.figure(figsize=(6.4, 5.0))
ax = fig.add_subplot(projection="3d", computed_zorder=False)
dibujar3d(ax, [x for x in d["solidos3d"] if x.get("grupo") != "Caja"], elev=20, azim=-60, fondo=())
ax.set_title("M3 ultra (CAD, sin la caja): celda, óptica, protoboards y FPGA", fontsize=9)
guardar(fig, "art_ultra_3d.pdf")

json.dump(res, open(os.path.join(HERE, "resultados_articulo.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=2)
print("figuras del artículo: art_celda_regiones, art_celda, art_coste_precision, art_ultra_3d (+ resultados_articulo.json)")
