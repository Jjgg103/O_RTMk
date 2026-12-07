#!/usr/bin/env python3
"""O_RTMk — figuras y tablas del documento del M3 ultra.

    python3 modelos/M3_ultra/docs/figuras/generar_figuras_ultra.py      (~2 min: celda y dos adquisiciones)

Escribe ultra_*.pdf, tabla_*_ultra.tex y resultados_ultra.json (las cifras que cita el documento). Todo sale
del motor (engine/cmake-build-release/ortmk), del CAD exportado (diseno.json, cad/geometria_ultra.json), del
programa de adquisición en modo simulado (pc/adquisicion_ia.py --simulado --sin-ia) y de los JSON del modelo
(instrumento, celda, costes, electrónica, montaje).
"""
import csv
import io
import json
import os
import subprocess
import sys
import tempfile

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
from matplotlib.patches import Polygon, Rectangle  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
UL = os.path.abspath(os.path.join(HERE, "..", ".."))
ROOT = os.path.abspath(os.path.join(UL, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "modelos", "comun"))
from figuras3d import dibujar3d  # noqa: E402

BIN = os.path.join(ROOT, "engine", "cmake-build-release", "ortmk")
INS = os.path.join(UL, "instrumento.json")
CEL = os.path.join(UL, "celda.json")
DIS = os.path.join(UL, "diseno.json")
GEO = os.path.join(UL, "cad", "geometria_ultra.json")
ADQ = os.path.join(UL, "pc", "adquisicion_ia.py")
# Opciones del presupuesto de incertidumbre del ultra (las mismas que cita costes.json).
OPC_INC = ["--lecturas", "16", "--termometro", "0.01", "--gradiente", "0.007", "--desfase-prisma", "0.03", "--tolerancia-nm", "0.5",
           "--barometro", "--celda-cerrada", "--sobrepresion", "18", "--sensor-presion", "5", "--u-patrones", "5e-6"]
plt.rcParams.update({"font.size": 9, "figure.dpi": 150, "axes.grid": True, "grid.alpha": 0.3})


def run(*args, js=True):
    r = subprocess.run([BIN, *args, *(["--json"] if js else [])], capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(r.stderr)
    return json.loads(r.stdout) if js else r.stdout


def tex(s):
    for a, b in (("\\", r"\textbackslash{}"), ("&", r"\&"), ("%", r"\%"), ("_", r"\_"), ("#", r"\#"), ("±", r"$\pm$"), ("Ω", r"$\Omega$"),
                 ("µ", r"$\mu$"), ("×", r"$\times$"), ("≈", r"$\approx$"), ("→", r"$\to$"), ("↔", r"$\leftrightarrow$"), ("←", r"$\leftarrow$"),
                 ("–", "--"), ("λ", r"$\lambda$"), ("β", r"$\beta$"), ("κ", r"$\kappa$"), ("²", r"$^2$"), ("³", r"$^3$"), ("⁻¹⁰", r"$^{-10}$"),
                 ("⁻⁶", r"$^{-6}$"), ("⁻⁵", r"$^{-5}$"), ("⁻⁴", r"$^{-4}$"), ("⁻³", r"$^{-3}$"), ("·", r"$\cdot$"), ("≠", r"$\neq$"),
                 ("≥", r"$\geq$"), ("≤", r"$\leq$"), ("Ø", r"\O{}"), ("‰", r"\textperthousand{}"), ("Δ", r"$\Delta$"), ("θ", r"$\theta$"),
                 ("−", "$-$"), ("₂", r"$_2$"), ("…", r"\ldots{}")):
        s = s.replace(a, b)
    return s


def coma(x, f="%.2f"):
    return (f % x).replace(".", "{,}")


d = json.load(open(DIS, encoding="utf-8"))
g = json.load(open(GEO, encoding="utf-8"))
ins = json.load(open(INS, encoding="utf-8"))
res = {}

# 1) Vista 3D del conjunto (sin la caja) y de la celda abierta.
fig = plt.figure(figsize=(7.2, 5.0))
ax = fig.add_subplot(projection="3d", computed_zorder=False)
dibujar3d(ax, [x for x in d["solidos3d"] if x.get("grupo") != "Caja"], etiquetas=("Celda", "Lente", "Sensor", "FPGA", "Protoboard", "Fluidica", "Peltier"),
          elev=20, azim=-60, fondo=())
ax.set_title("M3 ultra (CAD, sin la caja): celda, óptica, protoboards con la FPGA y fluídica", fontsize=9)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "ultra_3d_conjunto.pdf"), bbox_inches="tight")
plt.close(fig)

# 2) Sección por el plano de incidencia: prisma, LED, lente, sensor y los rayos del rango.
fig, ax = plt.subplots(figsize=(7.2, 4.2))
ax.add_patch(Polygon(g["prisma"]["poligono"], closed=True, fc="#8cc8f0", ec="k", lw=0.6))
le, se, led = g["lente"], g["sensor"], g["led"]
a = np.array(le["eje"])
n_ = np.array([-a[1], a[0]])
c = np.array(le["centro"])
ax.plot(*np.array([c - n_ * le["apertura_mm"] / 2, c + n_ * le["apertura_mm"] / 2]).T, color="#1f77b4", lw=3)
ax.annotate("lente f = %.1f mm" % le["focal_mm"], c, xytext=(c[0] + 8, c[1] + 8), fontsize=7, arrowprops=dict(arrowstyle="->", lw=0.6))
s0 = np.array(se["centro"])
u = np.array(se["direccion_pixeles"])
ax.plot(*np.array([s0 - u * se["longitud_activa_mm"] / 2, s0 + u * se["longitud_activa_mm"] / 2]).T, "k", lw=3)
ax.annotate("TCD1304 (%s mm)" % coma(se["longitud_activa_mm"], "%.1f").replace("{,}", ","), s0, xytext=(s0[0] - 30, s0[1] - 8), fontsize=7,
            arrowprops=dict(arrowstyle="->", lw=0.6))
lp = np.array(led["posicion"])
ax.plot(*lp, "o", color="#f0a020", ms=7)
ax.annotate("LED + difusor\n+ filtro 589 nm (3 nm)", lp, xytext=(lp[0] - 6, lp[1] - 16), fontsize=7, arrowprops=dict(arrowstyle="->", lw=0.6))
cols = ["#2ca02c", "#d62728", "#9467bd"]
for k, r in enumerate(g["rayos"]):
    p = np.array(r["puntos"])
    ax.plot(p[:, 0], p[:, 1], color=cols[k % 3], lw=0.9, label="n = %.3f (píxel %.0f)" % (r["n"], r["pixel"]))
pts = np.vstack([np.array(r["puntos"]) for r in g["rayos"]] + [np.array(g["prisma"]["poligono"]), lp[None, :]])
ax.set_xlim(pts[:, 0].min() - 8, pts[:, 0].max() + 8)
ax.set_ylim(pts[:, 1].min() - 8, max(pts[:, 1].max(), 0) + 12)
ax.set_aspect("equal")
ax.set_xlabel("x (mm)")
ax.set_ylabel("z (mm)")
ax.legend(fontsize=7, loc="upper right")
ax.set_title("Sección por el plano de incidencia (prisma de %d mm): cada índice cae en un píxel" % round(g["prisma"]["poligono"][1][0] * 2), fontsize=9)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "ultra_geometria.pdf"))
plt.close(fig)
res["rayos"] = [{"n": r["n"], "pixel": r["pixel"]} for r in g["rayos"]]
res["optica"] = {"focal_mm": le["focal_mm"], "prisma_mm": g["prisma"]["poligono"][1][0] * 2, "sensor_mm": se["longitud_activa_mm"]}

# 3) Perfil del borde con el instrumento del ultra (sacarosa al 20 %) y lo que se lee en todo el rango.
fig, axs = plt.subplots(1, 2, figsize=(7.4, 2.6))
rows = list(csv.reader(io.StringIO("\n".join(l for l in run("simular", "--config", INS, "--muestra", "sacarosa:20", js=False).splitlines()
                                             if not l.startswith("#")))))
h = rows[0]
data = np.array([[float(x) for x in r] for r in rows[1:]])
px, mu, rf, dk, ideal = (data[:, h.index(k)] for k in ("pixel", "muestra", "referencia", "oscuridad", "cociente_ideal"))
q = (mu - dk) / np.maximum(rf - dk, 1)
med = run("medir", "--config", INS, "--muestra", "sacarosa:20", "--metodo", "modelo")
e = med["borde_px"]
k0, k1 = int(max(0, e - 100)), int(min(len(px), e + 100))
axs[0].plot(px[k0:k1], q[k0:k1], color="C3", lw=0.6, label="simulado con ruido")
axs[0].plot(px[k0:k1], ideal[k0:k1], "k--", lw=0.7, label="ideal")
axs[0].axvline(e, color="k", lw=0.6, ls="--")
axs[0].set_xlabel("píxel")
axs[0].set_ylabel("muestra / referencia")
axs[0].set_title("sacarosa 20 %%: borde en el píxel %.1f" % e, fontsize=8)
axs[0].legend(fontsize=6, loc="lower right")
res["medida"] = {k: med[k] for k in ("borde_px", "n_20", "brix", "error", "dn_por_px", "contraste", "anchura_borde_px")}
bx, pxs = [], []
for b in (0, 10, 20, 30, 40, 50, 60, 70, 80):
    m = run("medir", "--config", INS, "--muestra", "sacarosa:%d" % b, "--metodo", "modelo")
    bx.append(b)
    pxs.append((m["borde_px"], m["error"] * 1e6))
axs[1].plot(bx, [p[0] for p in pxs], "o-", color="C0", ms=3)
axs[1].set_xlabel("sacarosa (°Bx)")
axs[1].set_ylabel("píxel del borde", color="C0")
a2 = axs[1].twinx()
a2.plot(bx, [p[1] for p in pxs], "s--", color="C3", ms=3)
a2.set_ylabel("error en n (×10⁻⁶)", color="C3")
a2.grid(False)
axs[1].set_title("Todo el rango: una lectura, sin calibrar", fontsize=8)
res["rango"] = [{"brix": b, "pixel": p[0], "error_n_1e6": p[1]} for b, p in zip(bx, pxs)]
fig.tight_layout()
fig.savefig(os.path.join(HERE, "ultra_perfil.pdf"))
plt.close(fig)

# 4) Presupuesto de incertidumbre (sacarosa al 20 %).
inc = run("incertidumbre", "--config", INS, "--muestra", "sacarosa:20", *OPC_INC)
res["incertidumbre"] = inc
cs = [x for x in inc["contribuciones"] if x["u_n"] > 1e-8]
fig, ax = plt.subplots(figsize=(7.2, 2.8))
ax.barh([x["fuente"] for x in cs][::-1], [x["u_n"] * 1e6 for x in cs][::-1], color="C0")
ax.axvline(inc["u_n"] * 1e6, color="C3", ls="--", lw=0.8, label="u combinada = %.1f·10⁻⁶" % (inc["u_n"] * 1e6))
ax.set_xlabel("u(n) (×10⁻⁶)")
ax.legend(fontsize=7)
ax.tick_params(axis="y", labelsize=7)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "ultra_incertidumbre.pdf"))
plt.close(fig)
with open(os.path.join(HERE, "tabla_incertidumbre_ultra.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{tabular}{p{5.6cm}rp{6.6cm}}\n\\toprule\nFuente & $u(n)$ ($10^{-6}$) & Cómo se obtiene \\\\\n\\midrule\n")
    for x in inc["contribuciones"]:
        v = x["u_n"] * 1e6
        f.write("%s & %s & %s \\\\\n" % (tex(x["fuente"]), coma(v, "%.1f") if v >= 0.05 or v == 0 else coma(v, "%.3f"), tex(x.get("nota", ""))))
    f.write("\\midrule\nCombinada & %s & $U(k=2) = %s\\cdot10^{-5}$ en $n$, $\\pm %s$~°Bx \\\\\n" % (
        coma(inc["u_n"] * 1e6, "%.1f"), coma(inc["U_n_k2"] * 1e5, "%.2f"), coma(inc["U_brix_k2"], "%.4f")))
    f.write("\\bottomrule\n\\end{tabular}\n")

# 5) Celda: la simulación axisimétrica (temperaturas, control, presión, error) y sus regiones.
celda = json.load(open(CEL, encoding="utf-8"))
colores = {"aislante": "#e8e3d3", "exterior": "#b8bec8", "frio": "#7fa7d9", "gas": "#f4f8ff", "interior": "#d9905a",
           "banda": "#222222", "muestra": "#3b7dd8", "prisma": "#a8dcef", "soporte": "#c9b38a", "ventana": "#cfefff",
           "tapa": "#9aa3ad", "membrana": "#8a5a9e"}
fig, ax = plt.subplots(figsize=(6.4, 4.2))
vistos = set()
for reg in celda["regiones"]:
    r0, r1 = reg["r_mm"]
    z0, z1 = reg["z_mm"]
    for signo in (1, -1):
        x0 = r0 if signo > 0 else -r1
        lab = None
        if signo > 0 and reg["rol"] not in vistos:
            lab = f'{reg["rol"]} ({reg["material"]})' if reg.get("material") else reg["rol"]
            vistos.add(reg["rol"])
        ax.add_patch(Rectangle((x0, z0), r1 - r0, z1 - z0, facecolor=colores.get(reg["rol"], "#dddddd"), edgecolor="#555555", lw=0.3, label=lab))
ax.set_xlim(-16, 16)
ax.set_ylim(min(r["z_mm"][0] for r in celda["regiones"]) - 1, max(r["z_mm"][1] for r in celda["regiones"]) + 1)
ax.set_aspect("equal")
ax.set_xlabel("r (mm)  (sección completa: el modelo usa r ≥ 0)")
ax.set_ylabel("z (mm)")
ax.legend(fontsize=7, loc="center left", bbox_to_anchor=(1.01, 0.5))
ax.grid(False)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "ultra_celda_regiones.pdf"), bbox_inches="tight")
plt.close(fig)

j = run("celda", "--celda", CEL, "--sin-instantaneas")
t = j["t_s"]
s = j["series"]
fig, axs = plt.subplots(2, 2, figsize=(7.2, 5.2), sharex=True)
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
fig.tight_layout()
fig.savefig(os.path.join(HERE, "ultra_celda.pdf"))
plt.close(fig)
res["celda"] = j["resumen"]
res["piezo"] = j.get("piezo_detecciones", [])
with open(os.path.join(HERE, "tabla_celda_ultra.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{tabular}{p{7.4cm}r}\n\\toprule\nMagnitud (28~°C de ambiente, muestra a 8~°C) & Valor \\\\\n\\midrule\n")
    R = j["resumen"]
    for nombre, v in (("Muestra al salir del serpentín (°C)", coma(R["T_muestra_entrada_C"], "%.1f")),
                      ("Tiempo hasta error $< 0{,}005$~°Bx (s)", coma(R["t_lista_s"], "%.0f")),
                      ("Muestra sobre el prisma $-$ termistor (°C)", coma(R["gradiente_contacto_termistor_C"], "%+.4f")),
                      ("Estabilidad de la muestra en régimen (mK)", coma(R["estabilidad_contacto_mK"], "%.2f")),
                      ("Prisma $-$ muestra (°C)", coma(R["desfase_prisma_C"], "%+.3f")),
                      ("Láser, media (mW ópticos)", coma(1000 * R["laser_medio_W"], "%.0f")),
                      ("Peltier, potencia eléctrica media (W)", coma(R["peltier_electrica_media_W"], "%.2f")),
                      ("Disipador sin ventilador (°C)", coma(R["disipador_C"], "%.1f")),
                      ("Consumo total (W)", coma(R["consumo_total_W"], "%.2f")),
                      ("Presión de la muestra encerrada (hPa)", coma(R["presion_media_hPa"], "%.0f")),
                      ("Volumen de muestra ($\\mu$L)", coma(R["volumen_muestra_uL"], "%.0f")),
                      ("Error final de la medida (°Bx)", coma(R["error_final_brix"], "%.4f"))):
        f.write("%s & %s \\\\\n" % (nombre, v))
    f.write("\\bottomrule\n\\end{tabular}\n")

# 6) Adquisición simulada (protocolo fijo, sin IA): con y sin una burbuja a los 60 s.
res["adquisicion"] = {}
fig, axs = plt.subplots(1, 2, figsize=(7.4, 2.6), sharey=False)
for k, (nombre, extra) in enumerate((("sin burbuja", []), ("burbuja a los 60 s", ["--evento-burbuja"]))):
    with tempfile.TemporaryDirectory() as tmp:
        sal = os.path.join(tmp, "adq.json")
        r = subprocess.run([sys.executable, ADQ, "--simulado", "sacarosa:20", "--sin-ia", "--salida", sal, *extra], capture_output=True, text=True, cwd=ROOT)
        if r.returncode != 0:
            sys.exit(r.stderr)
        adq = json.load(open(sal, encoding="utf-8"))
    ms = adq["medidas"]
    res["adquisicion"][nombre] = {"medidas": [{x: m.get(x) for x in ("ok", "brix", "contraste", "n_20_1atm", "T_C", "presion_hPa", "mensaje")} for m in ms],
                                  "resumen": r.stdout.strip().splitlines()[-2:]}
    axs[0].plot(range(1, len(ms) + 1), [m["brix"] for m in ms], "o-", color="C%d" % k, label=nombre)
    axs[1].plot(range(1, len(ms) + 1), [m["contraste"] for m in ms], "s-", color="C%d" % k, label=nombre)
axs[0].axhline(20, color="k", ls="--", lw=0.6)
axs[0].set_xlabel("medida n.º")
axs[0].set_ylabel("°Bx")
axs[0].legend(fontsize=7)
axs[0].set_title("Lectura de cada medida (16 lecturas)", fontsize=8)
axs[1].set_xlabel("medida n.º")
axs[1].set_ylabel("contraste del borde")
axs[1].set_title("La burbuja baja el contraste: se purga y se rellena", fontsize=8)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "ultra_adquisicion.pdf"))
plt.close(fig)

# 7) Comparativa de coste y prestaciones de todos los modelos.
comp = json.load(open(os.path.join(ROOT, "modelos", "comparativa_costes.json"), encoding="utf-8"))
CAMBIO = comp["tipo_cambio"]
fig, ax = plt.subplots(figsize=(6.0, 3.2))
for k, r in enumerate(comp["modelos"]):
    ax.errorbar(r["coste_tipico"], r["U_brix_k2"], xerr=[[r["coste_tipico"] - r["coste_min"]], [r["coste_max"] - r["coste_tipico"]]],
                fmt="o", color="C%d" % k, capsize=3, label=r["nombre"])
ax.set_xscale("log")
ax.set_yscale("log")
ax.set_xlabel("coste por unidad (€, típico y rango)")
ax.set_ylabel("U(k = 2) (°Bx)")
ax.legend(fontsize=6)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "ultra_comparativa.pdf"))
plt.close(fig)


def cop(x):
    return "{:,}".format(int(round(x * CAMBIO["EUR_COP"], -3))).replace(",", ".")


def eur(x):
    return ("%d" % x if abs(x - round(x)) < 1e-9 else "%.1f" % x).replace(".", "{,}")


with open(os.path.join(HERE, "tabla_comparativa_ultra.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{tabular}{@{}lrrrr@{}}\n\\toprule\nModelo & Coste (€) & Típico (€) & Típico (COP) & $U(k=2)$ (°Bx) \\\\\n\\midrule\n")
    for r in comp["modelos"]:
        u_ = r["U_brix_k2"]
        f.write("%s & %d--%d & %d & %s & $\\pm %s$ \\\\\n" % (tex(r["nombre"]), r["coste_min"], r["coste_max"], r["coste_tipico"],
                                                           "{:,}".format(r["coste_tipico_cop"]).replace(",", "."), coma(u_, "%.3f" if u_ < 0.01 else "%.2f")))
    f.write("\\bottomrule\n\\end{tabular}\n")

# 8) Lista de materiales (€ y COP).
cos = json.load(open(os.path.join(UL, "costes.json"), encoding="utf-8"))
lines, grupo, lo, hi = [], None, 0.0, 0.0
grupos = {}
for p in cos["partidas"]:
    if p["grupo"] != grupo:
        grupo = p["grupo"]
        lines.append(r"\multicolumn{5}{l}{\textit{%s}}\\" % tex(grupo))
    a, b = p["cantidad"] * p["precio_min"], p["cantidad"] * p["precio_max"]
    lo, hi = lo + a, hi + b
    gg = grupos.setdefault(p["grupo"], [0, 0])
    gg[0] += a
    gg[1] += b
    rg = eur(a) if a == b else eur(a) + "--" + eur(b)
    rc = cop(a) if a == b else cop(a) + "--" + cop(b)
    lines.append(r"%s & %s & %s & %s & %s \\" % (tex(p["pieza"]), tex(p["especificacion"]), p["cantidad"], rg, rc))
lines.append(r"\midrule")
lines.append(r"\textbf{Total} & & & \textbf{%d--%d} & \textbf{%s--%s} \\" % (round(lo), round(hi), cop(lo), cop(hi)))
res["costes"] = {"min": lo, "max": hi, "grupos": grupos, "operacion": cos.get("coste_operacion")}
with open(os.path.join(HERE, "tabla_partidas_ultra.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{longtable}{>{\\raggedright\\arraybackslash}p{3.0cm}>{\\raggedright\\arraybackslash}p{4.5cm}rrr}\n\\toprule\nPieza & Especificación & Ud. & € & COP \\\\\n\\midrule\n\\endhead\n"
            + "\n".join(lines) + "\n\\bottomrule\n\\end{longtable}\n")
with open(os.path.join(HERE, "texto_operacion_ultra.tex"), "w", encoding="utf-8") as f:
    op = cos["coste_operacion"]
    f.write("%s: %s--%s~€ por medida. %s\n" % (tex(op["concepto"]), coma(op["por_medida_min"]), coma(op["por_medida_max"]), tex(op["nota"])))

# 9) Electrónica: placas, calor y cables.
ele = json.load(open(os.path.join(UL, "electronica.json"), encoding="utf-8"))
nom = {c_["id"]: c_["nombre"] for c_ in ele["componentes"] + ele.get("externos", [])}
with open(os.path.join(HERE, "resumen_electronica_ultra.tex"), "w", encoding="utf-8") as f:
    f.write(tex(ele["resumen"]) + "\n")
with open(os.path.join(HERE, "tabla_electronica_ultra.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{longtable}{p{3.4cm}p{10.9cm}}\n\\toprule\nPlaca o pieza & Qué hace · dónde va \\\\\n\\midrule\n\\endhead\n")
    for c_ in ele["componentes"]:
        calor = " Disipa %s~W." % coma(c_["calor_W"], "%.3g") if c_.get("calor_W") else ""
        f.write("\\textbf{%s} & %s \\textit{%s}%s \\\\\n" % (tex(c_["nombre"]), tex(c_["que_hace"]), tex(c_["donde"]), calor))
    f.write("\\bottomrule\n\\end{longtable}\n")
with open(os.path.join(HERE, "tabla_cables_ultra.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{longtable}{rp{4.6cm}p{4.6cm}p{4.6cm}}\n\\toprule\nN.º & De & A & Señal \\\\\n\\midrule\n\\endhead\n")
    for i, cx in enumerate(ele["conexiones"], start=1):
        f.write("%d & %s & %s & %s \\\\\n" % (i, tex(nom.get(cx["de"], cx["de"])), tex(nom.get(cx["a"], cx["a"])), tex(cx["senal"])))
    f.write("\\bottomrule\n\\end{longtable}\n")
res["calor_total_W"] = sum(c_.get("calor_W", 0) for c_ in ele["componentes"])

# 10) Pasos de montaje.
mon = json.load(open(os.path.join(UL, "montaje.json"), encoding="utf-8"))
with open(os.path.join(HERE, "montaje_ultra.tex"), "w", encoding="utf-8") as f:
    f.write("\\paragraph{Tiempo.} %s.\n\n" % tex(mon["tiempo"]))
    f.write("\\paragraph{Herramientas.} %s.\n\n\\paragraph{Consumibles.} %s.\n\n" % (tex("; ".join(mon["herramientas"])), tex("; ".join(mon["consumibles"]))))
    f.write("\\begin{enumerate}[leftmargin=*]\n")
    for p in mon["pasos"]:
        tt = p["titulo"].split(". ", 1)[-1]
        f.write("\\item \\textbf{%s.} %s\\\\\\textit{Comprobación:} %s\n" % (tex(tt), tex(p["texto"]), tex(p["comprobacion"])))
    f.write("\\end{enumerate}\n")

with open(os.path.join(HERE, "resultados_ultra.json"), "w", encoding="utf-8") as f:
    json.dump(res, f, indent=1, ensure_ascii=False)
print("figuras M3 ultra: ultra_3d_conjunto, ultra_geometria, ultra_perfil, ultra_incertidumbre, ultra_celda(_regiones), "
      "ultra_adquisicion, ultra_comparativa + tablas (+ resultados_ultra.json)")
