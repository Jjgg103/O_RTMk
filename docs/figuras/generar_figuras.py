"""O_RTMk — genera las figuras y tablas de la documentación llamando al motor.

Uso (desde la raíz del proyecto, con el motor compilado):
    python3 docs/figuras/generar_figuras.py
"""
import json
import os
import subprocess
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "docs", "figuras")
BIN = os.path.join(ROOT, "engine", "cmake-build-release", "ortmk")
TMP = os.path.join(OUT, "_datos")
os.makedirs(TMP, exist_ok=True)

plt.rcParams.update({"font.size": 9, "figure.dpi": 150, "axes.grid": True, "grid.alpha": 0.3})


def run(*args):
    r = subprocess.run([BIN, *args], capture_output=True, text=True)
    if r.returncode not in (0, 2):
        sys.exit(r.stderr)
    return r.stdout


def csv(text):
    rows = [l for l in text.splitlines() if l and not l.startswith("#")]
    head = rows[0].split(",")
    data = [[float(x) for x in l.split(",")] for l in rows[1:]]
    return {h: [d[i] for d in data] for i, h in enumerate(head)}


# 1) Geometría (vista del plano de incidencia).
geo = json.loads(run("geometria"))
fig, ax = plt.subplots(figsize=(6.2, 4.2))
poly = geo["prisma"]["poligono"] + [geo["prisma"]["poligono"][0]]
ax.fill([p[0] for p in poly], [p[1] for p in poly], color="#9cc9e8", alpha=0.6, label="prisma " + geo["prisma"]["vidrio"])
ax.fill([-8, 8, 8, -8], [0, 0, 1.5, 1.5], color="#4c7bd9", alpha=0.5, label="muestra")
for ray, c in zip(geo["rayos"], ["#1f4fd1", "#2a9d2a", "#d12a2a"]):
    xs, ys = zip(*ray["puntos"])
    ax.plot(xs, ys, color=c, lw=1, label="n = %.3f" % ray["n"])
lc, la, D = geo["lente"]["centro"], geo["lente"]["eje"], geo["lente"]["apertura_mm"]
perp = (-la[1], la[0])
ax.plot([lc[0] - perp[0] * D / 2, lc[0] + perp[0] * D / 2], [lc[1] - perp[1] * D / 2, lc[1] + perp[1] * D / 2], color="k", lw=3, label="lente")
sc, sd, L = geo["sensor"]["centro"], geo["sensor"]["direccion_pixeles"], geo["sensor"]["longitud_activa_mm"]
ax.plot([sc[0] - sd[0] * L / 2, sc[0] + sd[0] * L / 2], [sc[1] - sd[1] * L / 2, sc[1] + sd[1] * L / 2], color="#b00", lw=4, label="sensor " + geo["sensor"]["modelo"])
lp = geo["led"]["posicion"]
ax.plot(lp[0], lp[1], "o", color="#f0b400", ms=9, label="LED 589 nm")
ax.set_aspect("equal")
ax.set_xlabel("x (mm)")
ax.set_ylabel("y (mm)")
ax.legend(fontsize=7, loc="lower left")
ax.set_title("Plano de incidencia del diseño de referencia")
fig.tight_layout()
fig.savefig(os.path.join(OUT, "geometria.pdf"))
plt.close(fig)

# 2) Perfiles: cociente medido para agua y sacarosa 40 °Bx.
fig, (a1, a2) = plt.subplots(2, 1, figsize=(6.2, 4.6), sharex=True)
for spec, c in [("agua", "#1f4fd1"), ("sacarosa:40", "#d1771f"), ("n:1.50", "#2a9d2a")]:
    d = csv(run("simular", "--muestra", spec, "--semilla", "3"))
    ratio = [(m - o) / (r - o) if r - o > 50 else float("nan") for m, r, o in zip(d["muestra"], d["referencia"], d["oscuridad"])]
    a2.plot(d["pixel"], ratio, color=c, lw=0.6, label=spec)
    a2.plot(d["pixel"], d["cociente_ideal"], color="k", lw=0.5, ls="--")
    if spec == "agua":
        a1.plot(d["pixel"], d["referencia"], color="#555", lw=0.8, label="referencia (prisma seco)")
        a1.plot(d["pixel"], d["muestra"], color=c, lw=0.8, label="agua")
        a1.plot(d["pixel"], d["oscuridad"], color="#999", lw=0.8, label="oscuridad")
a1.set_ylabel("ADU")
a1.legend(fontsize=7)
a2.set_ylabel("cociente")
a2.set_xlabel("píxel")
a2.set_ylim(0.0, 1.08)
a2.legend(fontsize=7, loc="lower right")
fig.tight_layout()
fig.savefig(os.path.join(OUT, "perfiles.pdf"))
plt.close(fig)

# 3) Calibración simulada y barrido del error en el rango.
nominal = os.path.join(TMP, "nominal.json")
real = os.path.join(TMP, "real.json")
with open(nominal, "w") as f:
    f.write(run("config"))
inst = json.load(open(nominal))
inst["sensor"]["pixel_eje"] += 2.5
inst["prisma"]["beta_deg"] += 0.03
inst["lente"]["focal_mm"] *= 1.003
json.dump(inst, open(real, "w"), indent=2)
pat = "agua,sacarosa:30,sacarosa:60,n:1.51"
results = {}
fig, ax = plt.subplots(figsize=(6.2, 3.4))
for metodo, c in [("gradiente", "#1f4fd1"), ("umbral", "#999999"), ("modelo", "#d12a2a")]:
    cal = os.path.join(TMP, "calibrado_%s.json" % metodo)
    results["calibracion_" + metodo] = json.loads(run("calibrar", "--patrones", pat, "--metodo", metodo, "--salida", cal, "--json"))
    d = csv(run("barrido", "--config", real, "--calibrado", cal, "--pasos", "45", "--semilla", "7"))
    e = d["error_" + metodo]
    ax.plot(d["n_verdadero"], [x * 1e5 for x in e], "o-", ms=2.5, lw=0.8, color=c, label=metodo)
    results["barrido_" + metodo] = {"rms": (sum(x * x for x in e) / len(e)) ** 0.5, "max": max(abs(x) for x in e)}
ax.axhline(0, color="k", lw=0.5)
ax.set_xlabel("n verdadero")
ax.set_ylabel("error de medida (×10⁻⁵)")
ax.set_title("Error tras calibrar con 4 patrones (instrumento con errores de fabricación)")
ax.legend(fontsize=7)
ax.set_ylim(-40, 40)
fig.tight_layout()
fig.savefig(os.path.join(OUT, "barrido_calibrado.pdf"))
plt.close(fig)

# 4) Repetibilidad y temperatura.
results["repetibilidad_agua"] = json.loads(run("repetibilidad", "--muestra", "agua", "--repeticiones", "40", "--json"))
results["repetibilidad_sacarosa60"] = json.loads(run("repetibilidad", "--muestra", "sacarosa:60", "--repeticiones", "40", "--json"))
temp = json.loads(run("temperatura", "--muestra", "sacarosa:20", "--metodo", "modelo", "--pasos", "13", "--json"))
fig, ax = plt.subplots(figsize=(6.2, 3.0))
T = [r["T_muestra_C"] for r in temp]
ax.plot(T, [r["n_T"] for r in temp], "o-", ms=3, label="n medido a T")
ax.plot(T, [r["n_20"] for r in temp], "s-", ms=3, label="nD20 con ATC")
ax.set_xlabel("T de la muestra (°C)")
ax.set_ylabel("n")
ax.set_title("Sacarosa 20 °Bx: compensación de temperatura")
ax.legend(fontsize=7)
fig.tight_layout()
fig.savefig(os.path.join(OUT, "temperatura.pdf"))
plt.close(fig)
results["temperatura_max_error_atc"] = max(abs(r["n_20"] - 1.36384) for r in temp)  # nD20 ICUMSA de 20 °Bx

# 5) Diseños con los tres sensores.
designs = {}
for s in ["TCD1304", "ILX554B", "TSL1401"]:
    designs[s] = json.loads(run("diseno", "--sensor", s, "--json"))
results["disenos"] = {s: {"focal_mm": d["instrumento"]["lente"]["focal_mm"], "beta_deg": d["instrumento"]["prisma"]["beta_deg"],
                          "dn_por_px": d["dn_por_px_centro"]} for s, d in designs.items()}

json.dump(results, open(os.path.join(OUT, "resultados.json"), "w"), indent=2, ensure_ascii=False)
print(json.dumps({k: v for k, v in results.items() if not k.startswith("calibracion")}, indent=1, ensure_ascii=False))
for k in ("calibracion_gradiente", "calibracion_modelo"):
    print(k, results[k]["valores"], "rms", results[k]["rms_despues"])
