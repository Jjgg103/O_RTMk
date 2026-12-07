#!/usr/bin/env python3
"""O_RTMk — figuras y tablas del documento del M3 (instrumento de referencia).

    python3 modelos/M3_completo/docs/figuras/generar_figuras_m3.py

Escribe m3_*.pdf, tabla_*_m3.tex y resultados_m3.json (las cifras que cita el documento). Todo sale
del motor (engine/cmake-build-release/ortmk), del CAD exportado (diseno.json, geometria_m3.json) y
de los JSON del modelo (costes, electrónica, montaje, escenario térmico).
"""
import csv
import io
import json
import os
import subprocess
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
from matplotlib.patches import Polygon  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
M3 = os.path.abspath(os.path.join(HERE, "..", ".."))
ROOT = os.path.abspath(os.path.join(M3, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "modelos", "comun"))
from figuras3d import dibujar3d  # noqa: E402

BIN = os.path.join(ROOT, "engine", "cmake-build-release", "ortmk")
DIS = os.path.join(M3, "diseno.json")
ESC = os.path.join(M3, "escenario_m3.json")
GEO = os.path.join(M3, "cad", "geometria_m3.json")
plt.rcParams.update({"font.size": 9, "figure.dpi": 150, "axes.grid": True, "grid.alpha": 0.3})


def run(*args, js=True):
    r = subprocess.run([BIN, *args, *(["--json"] if js else [])], capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(r.stderr)
    return json.loads(r.stdout) if js else r.stdout


def tex(s):
    for a, b in (("\\", r"\textbackslash{}"), ("&", r"\&"), ("%", r"\%"), ("_", r"\_"), ("#", r"\#"), ("±", r"$\pm$"), ("Ω", r"$\Omega$"),
                 ("µ", r"$\mu$"), ("×", r"$\times$"), ("≈", r"$\approx$"), ("→", r"$\to$"), ("–", "--"), ("λ", r"$\lambda$"),
                 ("β", r"$\beta$"), ("²", r"$^2$"), ("⁻⁶", r"$^{-6}$"), ("⁻⁵", r"$^{-5}$"), ("⁻⁴", r"$^{-4}$"), ("·", r"$\cdot$"), ("≠", r"$\neq$"), ("Ø", r"\O{}"), ("‰", r"\textperthousand{}")):
        s = s.replace(a, b)
    return s


def coma(x, f="%.2f"):
    return (f % x).replace(".", "{,}")


d = json.load(open(DIS, encoding="utf-8"))
g = json.load(open(GEO, encoding="utf-8"))
res = {}

# 1) Vista 3D del conjunto.
fig = plt.figure(figsize=(7.2, 5.2))
ax = fig.add_subplot(projection="3d", computed_zorder=False)
dibujar3d(ax, d["solidos3d"], etiquetas=("Prisma", "Montura", "TuboFuente", "TuboLente", "PlacaSensor", "Disipador", "STM32", "MAX31865", "Deflector"),
          elev=20, azim=-60, fondo=("panel", "electronica"))
ax.set_title("M3 montado (colores del CAD): montura termostatada, tubos de fuente y lente, sensor y electrónica", fontsize=9)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m3_3d_conjunto.pdf"), bbox_inches="tight")
plt.close(fig)

# 2) Sección por el plano de incidencia: prisma, fuente, lente, sensor y los rayos del rango.
fig, ax = plt.subplots(figsize=(7.2, 4.4))
COL = {"prisma": "#8cc8f0", "muestra": "#3c78e6", "base": "#b9bcc3", "termometro": "#3a3f47", "peltier": "#e8eaee", "disipador": "#8c96a3"}
for p in d["piezas"]:
    for poly in p["poligonos"]:
        ax.add_patch(Polygon(poly, closed=True, fc=COL.get(p["rol"], "#ccc"), ec="k", lw=0.6))
le, se, led = g["lente"], g["sensor"], g["led"]
a = np.array(le["eje"])
n_ = np.array([-a[1], a[0]])
c = np.array(le["centro"])
ax.plot(*np.array([c - n_ * le["apertura_mm"] / 2, c + n_ * le["apertura_mm"] / 2]).T, color="#1f77b4", lw=3)
ax.annotate("lente f = %.1f mm" % le["focal_mm"], c, xytext=(c[0] + 12, c[1] + 10), fontsize=7, arrowprops=dict(arrowstyle="->", lw=0.6))
s0 = np.array(se["centro"])
u = np.array(se["direccion_pixeles"])
ax.plot(*np.array([s0 - u * se["longitud_activa_mm"] / 2, s0 + u * se["longitud_activa_mm"] / 2]).T, "k", lw=3)
ax.annotate("TCD1304 (29,2 mm)", s0, xytext=(s0[0] - 38, s0[1] - 8), fontsize=7, arrowprops=dict(arrowstyle="->", lw=0.6))
lp = np.array(led["posicion"])
ax.plot(*lp, "o", color="#f0a020", ms=7)
ax.annotate("LED + difusor\n+ filtro 589 nm", lp, xytext=(lp[0] - 22, lp[1] - 16), fontsize=7, arrowprops=dict(arrowstyle="->", lw=0.6))
cols = ["#2ca02c", "#d62728", "#9467bd"]
for k, r in enumerate(g["rayos"]):
    p = np.array(r["puntos"])
    ax.plot(p[:, 0], p[:, 1], color=cols[k % 3], lw=0.9, label="n = %.3f (píxel %.0f)" % (r["n"], r["pixel"]))
ax.set_aspect("equal")
ax.set_xlim(-45, 90)
ax.set_ylim(-75, 32)
ax.set_xlabel("x (mm)")
ax.set_ylabel("z (mm)")
ax.legend(fontsize=7, loc="upper right")
ax.set_title("Sección por el plano de incidencia: el ángulo crítico de cada índice cae en un píxel", fontsize=9)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m3_geometria.pdf"))
plt.close(fig)
res["rayos"] = [{"n": r["n"], "pixel": r["pixel"]} for r in g["rayos"]]

# 3) Perfiles: cociente muestra / referencia (aire) para tres muestras.
fig, axs = plt.subplots(1, 3, figsize=(7.4, 2.4), sharey=True)
res["perfiles"] = {}
for ax, m in zip(axs, ["agua", "sacarosa:20", "miel:18"]):
    rows = list(csv.reader(io.StringIO("\n".join(l for l in run("simular", "--muestra", m, js=False).splitlines() if not l.startswith("#")))))
    h = rows[0]
    data = np.array([[float(x) for x in r] for r in rows[1:]])
    px, mu, rf, dk, ideal = (data[:, h.index(k)] for k in ("pixel", "muestra", "referencia", "oscuridad", "cociente_ideal"))
    q = (mu - dk) / np.maximum(rf - dk, 1)
    med = run("medir", "--muestra", m, "--metodo", "modelo")
    e = med["borde_px"]
    k0, k1 = int(max(0, e - 120)), int(min(len(px), e + 120))
    ax.plot(px[k0:k1], q[k0:k1], color="C3", lw=0.6, label="simulado con ruido")
    ax.plot(px[k0:k1], ideal[k0:k1], "k--", lw=0.7, label="ideal")
    ax.axvline(e, color="k", lw=0.6, ls="--")
    ax.set_title("%s: borde %.1f px" % (m, e), fontsize=8)
    ax.set_xlabel("píxel")
    res["perfiles"][m] = {"borde_px": e, "n_20": med["n_20"], "error": med["error"]}
axs[0].set_ylabel("muestra / referencia")
axs[0].legend(fontsize=6, loc="lower right")
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m3_perfiles.pdf"))
plt.close(fig)

# 4) Presupuesto de incertidumbre (sacarosa al 20 %).
inc = run("incertidumbre", "--muestra", "sacarosa:20", "--barometro")
res["incertidumbre"] = inc
cs = [x for x in inc["contribuciones"] if x["u_n"] > 0]
fig, ax = plt.subplots(figsize=(7.2, 2.8))
ax.barh([x["fuente"] for x in cs][::-1], [x["u_n"] * 1e6 for x in cs][::-1], color="C0")
ax.axvline(inc["u_n"] * 1e6, color="C3", ls="--", lw=0.8, label="u combinada = %.1f·10⁻⁶" % (inc["u_n"] * 1e6))
ax.set_xlabel("u(n) (×10⁻⁶)")
ax.legend(fontsize=7)
ax.tick_params(axis="y", labelsize=7)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m3_incertidumbre.pdf"))
plt.close(fig)
with open(os.path.join(HERE, "tabla_incertidumbre_m3.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{tabular}{p{5.6cm}rp{6.6cm}}\n\\toprule\nFuente & $u(n)$ ($10^{-6}$) & Cómo se obtiene \\\\\n\\midrule\n")
    for x in inc["contribuciones"]:
        f.write("%s & %s & %s \\\\\n" % (tex(x["fuente"]), coma(x["u_n"] * 1e6, "%.1f"), tex(x.get("nota", ""))))
    f.write("\\midrule\nCombinada & %s & $U(k=2) = %s\\cdot10^{-5}$ en $n$, $\\pm %s$~°Bx \\\\\n" % (
        coma(inc["u_n"] * 1e6, "%.1f"), coma(inc["U_n_k2"] * 1e5, "%.1f"), coma(inc["U_brix_k2"], "%.3f")))
    f.write("\\bottomrule\n\\end{tabular}\n")

# 5) Repetibilidad y error en todo el rango según el método de borde.
rep = run("repetibilidad", "--muestra", "sacarosa:20")
bar = run("barrido")
res["repetibilidad"] = rep
res["barrido"] = bar
with open(os.path.join(HERE, "tabla_metodos_m3.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{tabular}{lrr}\n\\toprule\nMétodo de borde & Repetibilidad $\\sigma_n$ ($10^{-6}$) & Error sistemático RMS, $n$ 1,31--1,53 ($10^{-6}$) \\\\\n\\midrule\n")
    for k, nom in (("gradiente", "máximo del gradiente"), ("umbral", "umbral al 50~\\%"), ("modelo", "modelo físico del perfil")):
        f.write("%s & %s & %s \\\\\n" % (nom, coma(rep[k]["desviacion"] * 1e6, "%.1f"), coma(bar["rms_" + k] * 1e6, "%.0f")))
    f.write("\\bottomrule\n\\end{tabular}\n")

# 6) Térmico: escenario de 28 °C y casos de ambiente.
fig, axs = plt.subplots(1, 2, figsize=(7.4, 2.6))
res["termico"] = {}
for nombre, extra, col in [("28 °C", [], "C3"), ("35 °C", ["--T-amb", "35"], "C1"), ("22 °C", ["--T-amb", "22"], "C0")]:
    t = run("termico", "--diseno", DIS, "--escenario", ESC, "--sin-instantaneas", *extra)
    se_ = t["series"]
    tt = np.array(se_["t_s"])
    axs[0].plot(tt, se_["T_contacto_C"], color=col, lw=1, label="cara de medida, " + nombre)
    if not extra:
        axs[0].plot(tt, se_["T_lectura_termometro_C"], "k--", lw=0.8, label="Pt100 (28 °C)")
    axs[1].plot(tt, t["control"]["potencia_W"], color=col, lw=0.9, label=nombre)
axs[0].set_ylim(17, 23)
axs[0].set_xlabel("t (s)")
axs[0].set_ylabel("°C")
axs[0].legend(fontsize=6)
axs[1].set_xlabel("t (s)")
axs[1].set_ylabel("Peltier → montura (W; < 0: extrae)")
axs[1].legend(fontsize=6)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m3_termico.pdf"))
plt.close(fig)
filas = []
for nombre, extra in [("15 °C", ["--T-amb", "15"]), ("22 °C", ["--T-amb", "22"]), ("28 °C", []), ("32 °C", ["--T-amb", "32"]), ("35 °C", ["--T-amb", "35"]),
                      ("38 °C", ["--T-amb", "38"]), ("28 °C, sin deflector", ["--aire-K-W", "1.5"]), ("28 °C, caja cerrada", ["--aire-K-W", "3.5"])]:
    t = run("termico", "--diseno", DIS, "--escenario", ESC, "--sin-instantaneas", *extra)
    c, b = t["control"], t["electronica"]
    filas.append({"caso": nombre, "T_cara": t["series"]["T_contacto_C"][-1], "T_pt100": t["series"]["T_lectura_termometro_C"][-1],
                  "sat": c.get("fraccion_saturada_final", 0), "Q": c["potencia_media_final_W"], "ef": c.get("eficiencia_final", 0),
                  "T_dis": c["T_disipador_final_C"], "total": b["total_W"], "A": b["corriente_fuente_A"], "aire": b["calentamiento_aire_C"],
                  "t_ok": t["medida"]["t_error_brix_menor_0_1_s"]})
res["termico"]["balance"] = filas
with open(os.path.join(HERE, "tabla_balance_m3.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{tabular}{lrrrrrrr}\n\\toprule\nCaso & Cara (°C) & Saturada & Calor (W) & Eficiencia & Disipador (°C) & Consumo (W) & Aire (°C) \\\\\n\\midrule\n")
    for r in filas:
        ef = coma(r["ef"]) if abs(r["Q"]) > 0.5 else "--"
        f.write("%s & %s & %s & %s & %s & %s & %s (%s A) & %s \\\\\n" % (
            r["caso"], coma(r["T_cara"]), "%.0f~\\%%" % (100 * r["sat"]), coma(r["Q"], "%+.1f"), ef, "%.0f" % r["T_dis"],
            coma(r["total"], "%.1f"), coma(r["A"]), coma(r["aire"], "%+.1f")))
    f.write("\\bottomrule\n\\end{tabular}\n")

# 7) Comparativa de coste y prestaciones de los tres modelos.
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
fig.savefig(os.path.join(HERE, "m3_comparativa.pdf"))
plt.close(fig)


def cop(x):
    return "{:,}".format(int(round(x * CAMBIO["EUR_COP"], -3))).replace(",", ".")


def eur(x):
    return ("%d" % x if abs(x - round(x)) < 1e-9 else "%.1f" % x).replace(".", "{,}")


with open(os.path.join(HERE, "tabla_comparativa_m3.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{tabular}{@{}lrrrr@{}}\n\\toprule\nModelo & Coste (€) & Típico (€) & Típico (COP) & $U(k=2)$ (°Bx) \\\\\n\\midrule\n")
    for r in comp["modelos"]:
        f.write("%s & %d--%d & %d & %s & $\\pm %s$ \\\\\n" % (tex(r["nombre"]), r["coste_min"], r["coste_max"], r["coste_tipico"],
                                                           "{:,}".format(r["coste_tipico_cop"]).replace(",", "."), coma(r["U_brix_k2"], "%.3f" if r["U_brix_k2"] < 0.01 else "%.2f")))
    f.write("\\bottomrule\n\\end{tabular}\n")

# 8) Lista de materiales (€ y COP).
cos = json.load(open(os.path.join(M3, "costes.json"), encoding="utf-8"))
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
res["costes"] = {"min": lo, "max": hi, "grupos": grupos}
with open(os.path.join(HERE, "tabla_partidas_m3.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{longtable}{>{\\raggedright\\arraybackslash}p{3.0cm}>{\\raggedright\\arraybackslash}p{4.5cm}rrr}\n\\toprule\nPieza & Especificación & Ud. & € & COP \\\\\n\\midrule\n\\endhead\n"
            + "\n".join(lines) + "\n\\bottomrule\n\\end{longtable}\n")

# 9) Electrónica: placas, calor y cables.
ele = json.load(open(os.path.join(M3, "electronica.json"), encoding="utf-8"))
nom = {c_["id"]: c_["nombre"] for c_ in ele["componentes"] + ele.get("externos", [])}
with open(os.path.join(HERE, "resumen_electronica_m3.tex"), "w", encoding="utf-8") as f:
    f.write(tex(ele["resumen"]) + "\n")
with open(os.path.join(HERE, "tabla_electronica_m3.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{longtable}{p{3.4cm}p{10.9cm}}\n\\toprule\nPlaca o pieza & Qué hace · dónde va \\\\\n\\midrule\n\\endhead\n")
    for c_ in ele["componentes"]:
        f.write("\\textbf{%s} & %s \\textit{%s} \\\\\n" % (tex(c_["nombre"]), tex(c_["que_hace"]), tex(c_["donde"])))
    f.write("\\bottomrule\n\\end{longtable}\n")
with open(os.path.join(HERE, "tabla_cables_m3.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{longtable}{rp{4.6cm}p{4.6cm}p{4.6cm}}\n\\toprule\nN.º & De & A & Señal \\\\\n\\midrule\n\\endhead\n")
    for i, cx in enumerate(ele["conexiones"], start=1):
        f.write("%d & %s & %s & %s \\\\\n" % (i, tex(nom.get(cx["de"], cx["de"])), tex(nom.get(cx["a"], cx["a"])), tex(cx["senal"])))
    f.write("\\bottomrule\n\\end{longtable}\n")
with open(os.path.join(HERE, "tabla_calor_m3.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{longtable}{p{3.6cm}rp{10.4cm}}\n\\toprule\nComponente & W & De dónde sale \\\\\n\\midrule\n\\endhead\n")
    tot = 0.0
    for c_ in ele["componentes"]:
        if "calor_W" not in c_:
            continue
        if not c_.get("calor_en_disipador"):
            tot += c_["calor_W"]
        f.write("%s & %s & %s%s \\\\\n" % (tex(c_["nombre"]), coma(c_["calor_W"]), tex(c_.get("calor_nota", "")),
                                         " \\textit{(Sale con el aire del disipador, por arriba.)}" if c_.get("calor_en_disipador") else ""))
    f.write("\\midrule\n\\textbf{Bajo la óptica} & \\textbf{%s} & más las pérdidas del puente H, que calcula el motor \\\\\n" % coma(tot))
    f.write("\\bottomrule\n\\end{longtable}\n")
res["calor_bajo_optica_W"] = tot

# 10) Otras muestras con el instrumento de referencia (a 20 °C, como mide el M3).
filas = []
for spec in ["agua", "sacarosa:20", "sacarosa:60", "glucosa:15", "sal:5", "agua_mar:35", "etanol:12", "glicerina:50", "miel:18", "aceite_oliva", "aceite_girasol"]:
    m = run("medir", "--muestra", spec, "--T", "20", "--metodo", "modelo")
    filas.append((m["muestra"].split(" (")[0], m.get("magnitud", ""), m.get("valor"), m["n_20"], m["error"], m.get("brix")))
res["muestras"] = filas
with open(os.path.join(HERE, "tabla_muestras_m3.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{tabular}{llrrrr}\n\\toprule\nMuestra & Magnitud & Medido & $n_D^{20}$ & Error en $n$ ($10^{-6}$) & °Bx \\\\\n\\midrule\n")
    for nombre, mag, val, n20, err, bx in filas:
        f.write("%s & %s & %s & %s & %s & %s \\\\\n" % (tex(nombre), tex(mag) if mag else "--", coma(val) if val is not None else "--",
                                                     coma(n20, "%.5f"), coma(err * 1e6, "%+.1f"), coma(bx, "%.2f") if bx is not None and "sacarosa" in mag else "--"))
    f.write("\\bottomrule\n\\end{tabular}\n")

# 11) Pasos de montaje.
mon = json.load(open(os.path.join(M3, "montaje.json"), encoding="utf-8"))
with open(os.path.join(HERE, "montaje_m3.tex"), "w", encoding="utf-8") as f:
    f.write("\\paragraph{Tiempo.} %s.\n\n" % tex(mon["tiempo"]))
    f.write("\\paragraph{Herramientas.} %s.\n\n\\paragraph{Consumibles.} %s.\n\n" % (tex("; ".join(mon["herramientas"])), tex("; ".join(mon["consumibles"]))))
    f.write("\\begin{enumerate}[leftmargin=*]\n")
    for p in mon["pasos"]:
        t = p["titulo"].split(". ", 1)[1]
        f.write("\\item \\textbf{%s.} %s\\\\\\textit{Comprobación:} %s\n" % (tex(t), tex(p["texto"]), tex(p["comprobacion"])))
    f.write("\\end{enumerate}\n")

with open(os.path.join(HERE, "resultados_m3.json"), "w", encoding="utf-8") as f:
    json.dump(res, f, indent=1, ensure_ascii=False)
print("figuras M3: m3_3d_conjunto, m3_geometria, m3_perfiles, m3_incertidumbre, m3_termico, m3_comparativa + tablas (+ resultados_m3.json)")
