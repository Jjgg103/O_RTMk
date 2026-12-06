"""O_RTMk M2 — figuras de la documentación, calculadas por el motor sobre el diseño exportado del CAD.

    python3 modelos/M2_intermedio/docs/figuras/generar_figuras_m2.py

Escribe m2_*.pdf y resultados_m2.json (las cifras que cita el documento).
"""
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
M2 = os.path.abspath(os.path.join(HERE, "..", ".."))
ROOT = os.path.abspath(os.path.join(M2, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "modelos", "comun"))
from figuras3d import dibujar3d  # noqa: E402

BIN = os.path.join(ROOT, "engine", "cmake-build-release", "ortmk")
DIS = os.path.join(M2, "diseno.json")
ESC = os.path.join(M2, "escenario_m2.json")
plt.rcParams.update({"font.size": 9, "figure.dpi": 150, "axes.grid": True, "grid.alpha": 0.3})
COL = {"prisma": "#8cc8f0", "muestra": "#3c78e6", "base": "#b9bcc3", "termometro": "#3a3f47", "peltier": "#e8eaee", "disipador": "#8c96a3"}


def run(*args, js=True):
    r = subprocess.run([BIN, *args, *(["--json"] if js else [])], capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(r.stderr)
    return json.loads(r.stdout) if js else r.stdout


d = json.load(open(DIS, encoding="utf-8"))
res = {}


def piezas(ax, fill=True):
    for p in d["piezas"]:
        for poly in p["poligonos"]:
            ax.add_patch(Polygon(poly, closed=True, fc=COL.get(p["rol"], "#ccc") if fill else "none", ec="k", lw=0.6))


# 1) Vista 3D del conjunto.
fig = plt.figure(figsize=(7.2, 4.6))
ax = fig.add_subplot(projection="3d", computed_zorder=False)
dibujar3d(ax, d["solidos3d"], etiquetas=("Laser", "Placa", "SensorLinea", "Disipador", "Microcontrolador", "PuenteH", "Fuente12V"),
          elev=22, azim=-62, fondo=("panel", "electronica"))
ax.set_title("M2 montado (colores del CAD): sensor de línea, Peltier con disipador y electrónica en el panel", fontsize=9)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m2_3d_conjunto.pdf"), bbox_inches="tight")
plt.close(fig)

# 2) Sección y abanico hasta el sensor (sacarosa 20 °Bx).
o = run("optica", "--diseno", DIS, "--muestra", "sacarosa:20", "--T", "20", "--dibujar", "31")
res["optica_s20"] = {k: o[k] for k in ("n_prisma", "n_muestra", "theta_c_deg", "borde_mm", "n_min", "n_max")}
fig, ax = plt.subplots(figsize=(7.2, 3.6))
piezas(ax)
L = d["laser"]
o0, u = np.array(L["origen"]), np.array(L["direccion"])
nrm = np.array([-u[1], u[0]])
ax.add_patch(Polygon([o0 + 6 * nrm, o0 - 6 * nrm, o0 - 6 * nrm - 35 * u, o0 + 6 * nrm - 35 * u], fc="#961e1e", ec="k", lw=0.6))
v = d["varilla"]
ax.add_patch(plt.Circle(v["centro"], v["radio_mm"], fc="#aae6d2", ec="k", lw=0.6))
for r in o["rayos"]:
    p = np.array(r["puntos"])
    ok = r["estado"] == "pantalla"
    ax.plot(p[:, 0], p[:, 1], color="red" if ok else "orange", lw=0.5, alpha=0.8 if ok else 0.3)
S = d["pantalla"]
so, su = np.array(S["origen"]), np.array(S["direccion"])
se = so + su * S["longitud_mm"]
ax.plot([so[0], se[0]], [so[1], se[1]], "k", lw=3)
b = so + su * o["borde_mm"]
ax.plot(*b, "ko", ms=4)
ax.annotate("TCD1304 (29,2 mm)\nborde en el píxel %.0f" % (o["borde_mm"] / 0.008 - 0.5), b, xytext=(b[0] + 8, b[1] + 18), fontsize=8,
            arrowprops=dict(arrowstyle="->", lw=0.6))
ax.set_aspect("equal")
ax.set_xlim(-75, 95)
ax.set_ylim(-50, 32)
ax.set_xlabel("x (mm)")
ax.set_ylabel("z (mm)")
ax.set_title("M2: sección por el plano de incidencia y abanico láser hasta el sensor — sacarosa 20 °Bx", fontsize=9)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m2_geometria.pdf"))
plt.close(fig)

# 3) Cociente muestra/referencia en el sensor, sin ruido y con ruido, cerca del borde.
fig, axs = plt.subplots(1, 2, figsize=(7.2, 2.6), sharey=True)
res["detector"] = {}
for ax, m in zip(axs, ["agua", "sacarosa:20"]):
    r = run("detector", "--diseno", DIS, "--muestra", m, "--T", "20", "--perfiles")
    res["detector"][m] = {k: r[k] for k in r if not k.startswith("cociente")}
    e = r["borde_verdadero_px"]
    k0, k1 = int(max(0, e - 150)), int(min(len(r["cociente_ideal"]), e + 150))
    px = np.arange(k0, k1)
    ax.plot(px, r["cociente_ruido"][k0:k1], color="0.6", lw=0.6, label="con ruido y moteado (una medida)")
    ax.plot(px, r["cociente_ideal"][k0:k1], "C3", lw=1.2, label="sin ruido")
    ax.axvline(e, color="k", lw=0.6, ls="--", label="ángulo crítico")
    ax.set_title("%s: borde %.1f ± %.2f px" % (m, r["borde_medio_px"], r["sigma_borde_px"]), fontsize=8)
    ax.set_xlabel("píxel")
axs[0].set_ylabel("muestra / referencia")
axs[0].legend(fontsize=6, loc="lower right")
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m2_cociente.pdf"))
plt.close(fig)

# 4) Térmico con PID: diseño corregido (disipador de 40 mm, DRV8874, deflector) frente al anterior
#    (disipador de 25 mm ≈ 6 K/W, DRV8871 de 0,57 Ω + bobina, sin deflector ≈ 1,5 K/W), con el calor de la electrónica.
import tempfile  # noqa: E402
_tmp = tempfile.mkdtemp()
_dold = json.load(open(DIS, encoding="utf-8"))
_dold["control"]["r_driver_ohm"] = 0.65
DIS_OLD = os.path.join(_tmp, "diseno_antes.json")
json.dump(_dold, open(DIS_OLD, "w"))
_eold = json.load(open(ESC, encoding="utf-8"))
_eold["fuentes"][0]["valor"] = 6.0
_eold["calentamiento_aire_K_W"] = 1.5
_eold["electronica_desde"] = os.path.join(M2, "electronica.json")
ESC_OLD = os.path.join(_tmp, "escenario_antes.json")
json.dump(_eold, open(ESC_OLD, "w"))
fig, axs = plt.subplots(1, 2, figsize=(7.4, 2.6))
res["termico"] = {}
casos = [("28 °C, diseño corregido", DIS, ESC, [], "C3"), ("28 °C, diseño anterior", DIS_OLD, ESC_OLD, [], "C1"),
         ("22 °C, diseño corregido", DIS, ESC, ["--T-amb", "22"], "C0")]
for nombre, dd, ee, extra, c in casos:
    t = run("termico", "--diseno", dd, "--escenario", ee, "--sin-instantaneas", *extra)
    se = t["series"]
    tt = np.array(se["t_s"])
    axs[0].plot(tt, se["T_contacto_C"], color=c, lw=1, label="cara de medida, " + nombre)
    if nombre.startswith("28 °C, diseño corregido"):
        axs[0].plot(tt, se["T_lectura_termometro_C"], "k--", lw=0.8, label="NTC (28 °C, corregido)")
    axs[1].plot(tt, t["control"]["potencia_W"], color=c, lw=0.9, label=nombre)
    res["termico"][nombre] = {
        "T_contacto_final": se["T_contacto_C"][-1], "T_ntc_final": se["T_lectura_termometro_C"][-1],
        "t_ok_s": t["medida"]["t_error_brix_menor_0_1_s"], "P_max_W": t["control"]["potencia_max_W"],
        "P_elec_max_W": t["control"]["potencia_electrica_max_W"], "P_media_final_W": t["control"]["potencia_media_final_W"],
        "oscilacion_C": t["control"]["oscilacion_T_contacto_final_C"],
    }
axs[0].set_ylim(14, 26)
axs[0].set_xlabel("t (s)")
axs[0].set_ylabel("°C")
axs[0].legend(fontsize=6)
axs[1].set_xlabel("t (s)")
axs[1].set_ylabel("calor hacia la placa (W)")
axs[1].legend(fontsize=6)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m2_termico.pdf"))
plt.close(fig)

# 4b) Balance térmico y eléctrico: casos de ambiente y de diseño (tabla del documento).
filas = []
for nombre, dd, ee, extra in [("22 °C", DIS, ESC, ["--T-amb", "22"]), ("28 °C", DIS, ESC, []), ("30 °C", DIS, ESC, ["--T-amb", "30"]),
                              ("32 °C", DIS, ESC, ["--T-amb", "32"]), ("32 °C, consigna 25 °C", DIS, ESC, ["--T-amb", "32", "--consigna", "25"]),
                              ("28 °C, sin deflector", DIS, ESC, ["--aire-K-W", "1.5"]), ("28 °C, caja cerrada", DIS, ESC, ["--aire-K-W", "3.5"]),
                              ("28 °C, diseño anterior", DIS_OLD, ESC_OLD, [])]:
    t = run("termico", "--diseno", dd, "--escenario", ee, "--sin-instantaneas", *extra)
    c, b = t["control"], t["electronica"]
    filas.append({"caso": nombre, "T_cara": t["series"]["T_contacto_C"][-1], "sat": c.get("fraccion_saturada_final", 0),
                  "Q": -c["potencia_media_final_W"], "ef": c.get("eficiencia_final", 0), "T_dis": c["T_disipador_final_C"],
                  "total": b["total_W"], "A": b["corriente_fuente_A"], "aire": b["calentamiento_aire_C"], "drv": b["perdidas_driver_W"]})
res["balance"] = filas
with open(os.path.join(HERE, "tabla_balance_m2.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{tabular}{lrrrrrrr}\n\\toprule\nCaso & Cara (°C) & Saturada & Calor (W) & Eficiencia & Disipador (°C) & Consumo (W) & Aire (°C) \\\\\n\\midrule\n")
    for r in filas:
        f.write("%s & %s & %s & %s & %s & %s & %s (%s A) & %s \\\\\n" % (
            r["caso"], ("%.2f" % r["T_cara"]).replace(".", "{,}"), ("%.0f~\\%%" % (100 * r["sat"])), ("%.1f" % r["Q"]).replace(".", "{,}"),
            ("%.2f" % r["ef"]).replace(".", "{,}"), ("%.0f" % r["T_dis"]), ("%.1f" % r["total"]).replace(".", "{,}"),
            ("%.2f" % r["A"]).replace(".", "{,}"), ("%+.1f" % r["aire"]).replace(".", "{,}")))
    f.write("\\bottomrule\n\\end{tabular}\n")

# 5) Presupuestos de incertidumbre del M2 y del M1.
u2 = run("incertidumbre", "--diseno", DIS, "--muestra", "sacarosa:20", "--T", "20", "--gradiente", "0.7", "--barometro")
u1 = run("incertidumbre", "--diseno", os.path.join(ROOT, "modelos", "M1_minimo", "diseno.json"), "--muestra", "sacarosa:20", "--T", "22",
         "--gradiente", "0.5")
res["incertidumbre_m2"], res["incertidumbre_m1"] = u2, u1
fig, axs = plt.subplots(1, 2, figsize=(7.4, 3.0), sharex=True)
for ax, u, t in [(axs[0], u1, "M1: U = ±%.2f °Bx"), (axs[1], u2, "M2: U = ±%.2f °Bx")]:
    items = sorted([i for i in u["contribuciones"] if i["u_n"] > 0], key=lambda x: x["u_n"])
    ax.barh([i["fuente"] for i in items], [i["u_n"] for i in items], color="#3a78c9")
    ax.set_xscale("log")
    ax.set_xlim(1e-7, 2e-3)
    ax.set_xlabel("u(n)")
    ax.tick_params(axis="y", labelsize=5.5)
    ax.set_title(t % u["U_brix_k2"], fontsize=8)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m2_incertidumbre.pdf"))
plt.close(fig)

# 6) Coste frente a incertidumbre de los modelos, y sensibilidad del M2.
subprocess.run([sys.executable, os.path.join(ROOT, "modelos", "comparativa_costes.py")], check=True, capture_output=True)
comp = json.load(open(os.path.join(ROOT, "modelos", "comparativa_costes.json"), encoding="utf-8"))
cos = json.load(open(os.path.join(M2, "costes.json"), encoding="utf-8"))
res["comparativa"] = comp["modelos"]
fig, axs = plt.subplots(1, 2, figsize=(7.4, 2.9))
ax = axs[0]
for i, r in enumerate(comp["modelos"]):
    ax.errorbar(r["coste_tipico"], r["U_brix_k2"], xerr=[[r["coste_tipico"] - r["coste_min"]], [r["coste_max"] - r["coste_tipico"]]],
                fmt="o", color="C%d" % i, capsize=3, label=r["nombre"])
ax.set_xscale("log")
ax.set_yscale("log")
ax.set_xlabel("coste por unidad (€)")
ax.set_ylabel("U(k=2) (°Bx)")
ax.legend(fontsize=5.5, loc="lower left")
ax = axs[1]
cases = cos["sensibilidad"]["casos"]
ax.barh([c["caso"] for c in cases][::-1], [c["U_brix_k2"] for c in cases][::-1], color="#3a78c9")
ax.axvline(cases[0]["U_brix_k2"], color="k", lw=0.6, ls="--")
ax.set_xlabel("U(k=2) del M2 (°Bx)")
ax.tick_params(axis="y", labelsize=6)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m2_costes.pdf"))
plt.close(fig)

with open(os.path.join(HERE, "resultados_m2.json"), "w", encoding="utf-8") as f:
    json.dump(res, f, indent=1, ensure_ascii=False)
print("figuras M2: m2_3d_conjunto, m2_geometria, m2_cociente, m2_termico, m2_incertidumbre, m2_costes (+ resultados_m2.json)")


# 7) Tabla de la lista de materiales para el documento (desde costes.json).
def tex(s):
    for a, b in (("\\", r"\textbackslash{}"), ("&", r"\&"), ("%", r"\%"), ("_", r"\_"), ("#", r"\#"), ("±", r"$\pm$"), ("Ω", r"$\Omega$"),
                 ("µ", r"$\mu$"), ("×", r"$\times$"), ("≈", r"$\approx$"), ("→", r"$\to$"), ("–", "--")):
        s = s.replace(a, b)
    return s


def eur(x):
    return ("%d" % x if abs(x - round(x)) < 1e-9 else "%.1f" % x).replace(".", "{,}")


def rango(a, b):
    return eur(a) if abs(a - b) < 1e-9 else eur(a) + "--" + eur(b)


CAMBIO = json.load(open(os.path.join(ROOT, "modelos", "tipo_cambio.json"), encoding="utf-8"))


def cop(x):
    return "{:,}".format(int(round(x * CAMBIO["EUR_COP"], -3))).replace(",", ".")


def rango_cop(a, b):
    return cop(a) if abs(a - b) < 1e-9 else cop(a) + "--" + cop(b)


lines, grupo = [], None
for p in cos["partidas"]:
    if p["grupo"] != grupo:
        grupo = p["grupo"]
        lines.append(r"\multicolumn{5}{l}{\textit{%s}}\\" % tex(grupo))
    v = {"con_peltier": " (solo completa)", "sin_peltier": " (solo sin Peltier)"}.get(p.get("solo_variante", ""), "")
    lines.append(r"%s%s & %s & %s & %s & %s \\" % (tex(p["pieza"]), v, tex(p["especificacion"]), p["cantidad"],
                                                     rango(p["cantidad"] * p["precio_min"], p["cantidad"] * p["precio_max"]),
                                                     rango_cop(p["cantidad"] * p["precio_min"], p["cantidad"] * p["precio_max"])))
tot = {r["variante"]: r for r in comp["modelos"] if r["modelo"] == "M2_intermedio"}
lines.append(r"\midrule")
for k, n in (("con_peltier", "Total, versión completa"), ("sin_peltier", "Total, sin Peltier")):
    r = tot[k]
    lines.append(r"\textbf{%s} & & & \textbf{%d--%d} & \textbf{%s--%s} \\" % (n, r["coste_min"], r["coste_max"], cop(r["coste_min"]), cop(r["coste_max"])))
with open(os.path.join(HERE, "tabla_partidas_m2.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{longtable}{p{3.2cm}p{6.0cm}rrr}\n\\toprule\nPieza & Especificación & Ud. & € & COP \\\\\n\\midrule\n\\endhead\n"
            + "\n".join(lines) + "\n\\bottomrule\n\\end{longtable}\n")

# 8) Tabla de la electrónica (qué hace cada placa y cómo se conecta), desde ../electronica.json.
ele = json.load(open(os.path.join(HERE, "..", "..", "electronica.json"), encoding="utf-8"))
nom = {c["id"]: c["nombre"] for c in ele["componentes"] + ele.get("externos", [])}
with open(os.path.join(HERE, "tabla_electronica_m2.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{longtable}{p{3.4cm}p{11.2cm}}\n\\toprule\nPlaca o pieza & Qué hace · dónde va \\\\\n\\midrule\n\\endhead\n")
    for c in ele["componentes"]:
        f.write("\\textbf{%s} & %s \\textit{%s} \\\\\n" % (tex(c["nombre"]), tex(c["que_hace"]), tex(c["donde"])))
    f.write("\\bottomrule\n\\end{longtable}\n")
with open(os.path.join(HERE, "tabla_cables_m2.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{longtable}{rp{4.6cm}p{4.6cm}p{4.6cm}}\n\\toprule\nN.º & De & A & Señal \\\\\n\\midrule\n\\endhead\n")
    for i, cx in enumerate(ele["conexiones"], start=1):
        f.write("%d & %s & %s & %s \\\\\n" % (i, tex(nom.get(cx["de"], cx["de"])), tex(nom.get(cx["a"], cx["a"])), tex(cx["senal"])))
    f.write("\\bottomrule\n\\end{longtable}\n")
with open(os.path.join(HERE, "tabla_calor_m2.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{longtable}{p{3.6cm}rp{10.4cm}}\n\\toprule\nComponente & W & De dónde sale \\\\\n\\midrule\n\\endhead\n")
    tot = 0.0
    for c in ele["componentes"]:
        if "calor_W" not in c:
            continue
        if not c.get("calor_en_disipador"):
            tot += c["calor_W"]
        f.write("%s & %s & %s%s \\\\\n" % (tex(c["nombre"]), ("%.2f" % c["calor_W"]).replace(".", "{,}"), tex(c.get("calor_nota", "")),
                                             " \\textit{(Sale con el aire del disipador, por arriba.)}" if c.get("calor_en_disipador") else ""))
    f.write("\\midrule\n\\textbf{Bajo la óptica} & \\textbf{%s} & más las pérdidas del puente H, que calcula el motor \\\\\n" % ("%.2f" % tot).replace(".", "{,}"))
    f.write("\\bottomrule\n\\end{longtable}\n")
print("tablas M2: tabla_partidas_m2, tabla_electronica_m2, tabla_cables_m2, tabla_calor_m2, tabla_balance_m2")
with open(os.path.join(HERE, "resumen_electronica_m2.tex"), "w", encoding="utf-8") as f:
    f.write(tex(ele["resumen"]) + "\n")

# 9) Otras muestras medidas con el M2 (simulación a 23 °C con ATC del agua).
filas = []
for spec in ["sacarosa:20", "glucosa:15", "sal:5", "agua_mar:35", "etanol:12", "glicerina:30", "miel:18", "aceite_oliva"]:
    m = run("medir", "--diseno", DIS, "--muestra", spec, "--T", "23", "--metodo", "modelo")
    filas.append((m["muestra"].split(" (")[0], m.get("magnitud", ""), m.get("valor"), m["n_20"], m.get("brix")))
res["muestras"] = filas
with open(os.path.join(HERE, "tabla_muestras_m2.tex"), "w", encoding="utf-8") as f:
    f.write("\\begin{tabular}{llrrr}\n\\toprule\nMuestra & Magnitud & Medido & $n_D^{20}$ & °Bx (escala de sacarosa) \\\\\n\\midrule\n")
    for nombre, mag, val, n20, bx in filas:
        f.write("%s & %s & %s & %s & %s \\\\\n" % (tex(nombre), tex(mag) if mag else "--", ("%.2f" % val).replace(".", "{,}") if val is not None else "--",
                                                ("%.4f" % n20).replace(".", "{,}"), ("%.1f" % bx).replace(".", "{,}") if bx is not None else "--"))
    f.write("\\bottomrule\n\\end{tabular}\n")
with open(os.path.join(HERE, "resultados_m2.json"), "w", encoding="utf-8") as f:
    json.dump(res, f, indent=1, ensure_ascii=False)
print("tabla M2: tabla_muestras_m2")
