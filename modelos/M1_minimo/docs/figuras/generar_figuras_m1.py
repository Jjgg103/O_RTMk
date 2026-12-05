"""O_RTMk M1 — figuras de la documentación, calculadas por el motor sobre el diseño exportado del CAD.

    python3 modelos/M1_minimo/docs/figuras/generar_figuras_m1.py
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
M1 = os.path.abspath(os.path.join(HERE, "..", ".."))
ROOT = os.path.abspath(os.path.join(M1, "..", ".."))
BIN = os.path.join(ROOT, "engine", "cmake-build-release", "ortmk")
DIS = os.path.join(M1, "diseno.json")
plt.rcParams.update({"font.size": 9, "figure.dpi": 150, "axes.grid": True, "grid.alpha": 0.3})
COL = {"prisma": "#8cc8f0", "muestra": "#3c78e6", "base": "#b9bcc3", "termometro": "#5a5a5f"}


def run(*args, js=True):
    r = subprocess.run([BIN, *args, *(["--json"] if js else [])], capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(r.stderr)
    return json.loads(r.stdout) if js else r.stdout


d = json.load(open(DIS, encoding="utf-8"))
res = {}


def piezas(ax, alpha=1.0, fill=True):
    for p in d["piezas"]:
        for poly in p["poligonos"]:
            ax.add_patch(Polygon(poly, closed=True, fc=COL.get(p["rol"], "#ccc") if fill else "none", ec="k", lw=0.6, alpha=alpha))


# 1) Geometría + rayos (sacarosa 20 °Bx).
o = run("optica", "--diseno", DIS, "--muestra", "sacarosa:20", "--T", "22", "--dibujar", "31")
res["optica_s20"] = {k: o[k] for k in ("n_prisma", "n_muestra", "theta_c_deg", "borde_mm", "dn_por_mm", "n_min", "n_max",
                                        "desenfoque_borde_mm", "fraccion_potencia_en_muestra")}
fig, ax = plt.subplots(figsize=(7.2, 4.2))
piezas(ax)
L = d["laser"]
o0, u = np.array(L["origen"]), np.array(L["direccion"])
nrm = np.array([-u[1], u[0]])
ax.add_patch(Polygon([o0 + 6 * nrm, o0 - 6 * nrm, o0 - 6 * nrm - 35 * u, o0 + 6 * nrm - 35 * u], fc="#961e1e", ec="k", lw=0.6))
v = d["varilla"]
ax.add_patch(plt.Circle(v["centro"], v["radio_mm"], fc="#aae6d2", ec="k", lw=0.6))
for r in o["rayos"]:
    p = np.array(r["puntos"])
    ax.plot(p[:, 0], p[:, 1], color="red" if r["estado"] == "pantalla" else "orange", lw=0.5, alpha=0.8 if r["estado"] == "pantalla" else 0.3)
S = d["pantalla"]
so, su = np.array(S["origen"]), np.array(S["direccion"])
se = so + su * S["longitud_mm"]
ax.plot([so[0], se[0]], [so[1], se[1]], "k", lw=2.5)
for s in range(0, int(S["longitud_mm"]) + 1, 10):
    q = so + su * s
    ax.text(q[0] + 2, q[1], str(s), fontsize=6, va="center")
b = so + su * o["borde_mm"]
ax.plot(*b, "k<", ms=6)
ax.annotate("borde %.1f mm" % o["borde_mm"], b, xytext=(b[0] - 70, b[1] - 6), fontsize=8, arrowprops=dict(arrowstyle="->", lw=0.6))
ax.set_aspect("equal")
ax.set_xlim(-85, 180)
ax.set_ylim(-100, 40)
ax.set_xlabel("x (mm)")
ax.set_ylabel("z (mm)")
ax.set_title("M1: sección por el plano de incidencia (CAD) y abanico láser — sacarosa 20 °Bx", fontsize=9)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m1_geometria.pdf"))
plt.close(fig)

# 2) Perfiles en la pantalla para varias muestras.
fig, ax = plt.subplots(figsize=(7, 2.8))
res["bordes"] = {}
for m, c in [("agua", "C0"), ("sacarosa:10", "C1"), ("sacarosa:20", "C2"), ("sacarosa:40", "C3"), ("sacarosa:60", "C4")]:
    o = run("optica", "--diseno", DIS, "--muestra", m, "--T", "20", "--dibujar", "3")
    ax.plot(o["pantalla"]["s_mm"], o["pantalla"]["intensidad"], color=c, lw=1, label=m)
    ax.axvline(o["borde_mm"], color=c, lw=0.6, ls="--")
    res["bordes"][m] = o["borde_mm"]
ax.set_xlabel("posición en la regla s (mm)")
ax.set_ylabel("intensidad relativa")
ax.legend(fontsize=7, ncol=5, loc="upper right")
ax.set_xlim(0, d["pantalla"]["longitud_mm"])
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m1_perfiles.pdf"))
plt.close(fig)

# 3) Escenario térmico de referencia: muestra de nevera (8 °C) en ambiente de 22 °C.
tmp = os.path.join(HERE, "_termico.json")
run("termico", "--diseno", DIS, "--muestra", "sacarosa:12", "--T-muestra", "8", "--duracion", "600", "--instantaneas", "61", "--salida", tmp, js=False)
t = json.load(open(tmp, encoding="utf-8"))
os.remove(tmp)
g = t["malla"]
nx, nz, x0, z0, dx = g["nx"], g["nz"], g["x0_mm"], g["z0_mm"], g["dx_mm"]
cell = np.array(g["pieza"]).reshape(nz, nx)
ts = np.array(t["instantaneas"]["t_s"])
fig, axs = plt.subplots(1, 4, figsize=(7.4, 1.9), sharey=True)
for ax, tt in zip(axs, [10, 40, 120, 600]):
    k = int(np.argmin(abs(ts - tt)))
    f = np.array(t["instantaneas"]["T_C"][k]).reshape(nz, nx)
    f = np.ma.masked_where(cell < 0, f)
    im = ax.imshow(f, origin="lower", extent=[x0, x0 + nx * dx, z0, z0 + nz * dx], cmap="turbo", vmin=8, vmax=22)
    piezas(ax, fill=False)
    ax.set_xlim(-25, 35)
    ax.set_ylim(-23, 8)
    ax.set_title("t = %.0f s" % ts[k], fontsize=8)
    ax.set_aspect("equal")
    ax.grid(False)
    ax.tick_params(labelsize=6)
fig.colorbar(im, ax=axs, shrink=0.9, label="°C")
fig.savefig(os.path.join(HERE, "m1_mapas.pdf"), bbox_inches="tight")
plt.close(fig)

se = t["series"]
tt = np.array(se["t_s"])
fig, axs = plt.subplots(1, 3, figsize=(7.4, 2.4))
axs[0].plot(tt, se["T_contacto_C"], "C3", label="cara de medida")
axs[0].plot(tt, se["T_lectura_termometro_C"], "k--", label="termómetro")
for p in t["piezas"]:
    axs[0].plot(tt, p["series"]["T_media_C"], lw=0.8, label=p["rol"])
axs[0].set_xlabel("t (s)")
axs[0].set_ylabel("°C")
axs[0].legend(fontsize=6)
for f in t["flujos_entre_piezas"]:
    axs[1].plot(tt, np.array(f["W"]) * 1e3, lw=0.9, label="%s→%s" % (f["de"], f["a"]))
axs[1].set_ylim(-60, 300)
axs[1].set_xlabel("t (s)")
axs[1].set_ylabel("mW")
axs[1].legend(fontsize=6)
axs[2].plot(tt, np.array(se["brix_estimado"]) - t["medida"]["brix_real"], "C3")
axs[2].axhspan(-0.1, 0.1, color="0.85")
axs[2].set_xlabel("t (s)")
axs[2].set_ylabel("error °Bx")
axs[2].set_ylim(-0.2, 1.0)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m1_termico.pdf"))
plt.close(fig)
res["termico"] = {
    "piezas": [{k: p[k] for k in ("rol", "material", "masa_g", "capacidad_calorifica_J_K", "difusividad_mm2_s")} for p in t["piezas"]],
    "t_ok_s": t["medida"]["t_error_brix_menor_0_1_s"],
    "T_contacto_final": se["T_contacto_C"][-1], "T_termometro_final": se["T_lectura_termometro_C"][-1],
    "balance_J": se["balance_energia_J"][-1],
}

# 4) Variantes térmicas: tiempo hasta error < 0,1 °Bx.
var = {}
for nombre, extra in [("aluminio", []), ("acrílico", ["--placa", "acrilico"]), ("aluminio + pasta", ["--pasta"]),
                      ("termómetro en la muestra", ["--termometro-en", "muestra"]), ("con tapa", ["--tapa"])]:
    out = run("termico", "--diseno", DIS, "--muestra", "sacarosa:12", "--T-muestra", "8", "--duracion", "900", "--paso", "1",
              "--sin-instantaneas", *extra)
    var[nombre] = out["medida"]["t_error_brix_menor_0_1_s"]
res["variantes_t_ok"] = var

# 5) Presupuesto de incertidumbre.
u = run("incertidumbre", "--diseno", DIS, "--muestra", "sacarosa:20", "--T", "22", "--gradiente", "0.5")
res["incertidumbre"] = u
items = sorted(u["contribuciones"], key=lambda x: x["u_n"])
fig, ax = plt.subplots(figsize=(7, 2.6))
ax.barh([i["fuente"] for i in items], [i["u_n"] for i in items], color="#3a78c9")
ax.set_xscale("log")
ax.set_xlabel("u(n)")
ax.tick_params(axis="y", labelsize=7)
fig.tight_layout()
fig.savefig(os.path.join(HERE, "m1_incertidumbre.pdf"))
plt.close(fig)

json.dump(res, open(os.path.join(HERE, "resultados_m1.json"), "w", encoding="utf-8"), indent=1, ensure_ascii=False)
print(json.dumps(res, indent=1, ensure_ascii=False))


# ---------- Vistas 3D del conjunto desde la malla del CAD (colores del CAD) ----------
from mpl_toolkits.mplot3d.art3d import Poly3DCollection  # noqa: E402

SOL = d.get("solidos3d", [])


def dibujar3d(ax, desplaz=None, sin=(), etiquetas=False, elev=24, azim=-58):
    luz = np.array([-0.35, -0.55, 0.75])
    luz /= np.linalg.norm(luz)
    # Orden fijo de dibujo (matplotlib ordena por colección): primero el panel y la pantalla, que quedan detrás.
    orden = sorted(SOL, key=lambda s: {"panel": 0, "pantalla": 1}.get(s["rol"], 2))
    for zo, s in enumerate(orden):
        if s["nombre"] in sin:
            continue
        v = np.array(s["vertices"], dtype=float)
        if desplaz and s["nombre"] in desplaz:
            v = v + np.array(desplaz[s["nombre"]])
        t = np.array(s["triangulos"], dtype=int).reshape(-1, 3)
        tri = v[t]
        n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
        base = np.array(matplotlib.colors.to_rgb(s["color"]))
        sh = 0.45 + 0.55 * np.abs(n @ luz)
        cols = np.clip(base[None, :] * sh[:, None], 0, 1)
        alfa = max(0.25, float(s.get("alfa", 1.0)))
        pc = Poly3DCollection(tri, facecolors=np.c_[cols, np.full(len(cols), alfa)], edgecolors="none", zorder=zo)
        ax.add_collection3d(pc)
        if etiquetas and s["rol"] != "panel" and (etiquetas is True or s["nombre"] in etiquetas):
            c = (v.min(0) + v.max(0)) / 2
            ax.text(c[0], c[1], v[:, 2].max() + 4, s["nombre"], fontsize=6.5, ha="center",
                    bbox=dict(boxstyle="round,pad=0.15", fc="white", ec="0.6", lw=0.4, alpha=0.85), zorder=100)
    todos = np.vstack([np.array(s["vertices"]) + (np.array(desplaz[s["nombre"]]) if desplaz and s["nombre"] in desplaz else 0)
                       for s in SOL if s["nombre"] not in sin])
    mn, mx = todos.min(0), todos.max(0)
    ax.set_xlim(mn[0], mx[0]); ax.set_ylim(mn[1], mx[1]); ax.set_zlim(mn[2], mx[2])
    ax.set_box_aspect(mx - mn)
    ax.view_init(elev=elev, azim=azim)
    ax.set_xlabel("x (mm)", labelpad=-6); ax.set_ylabel("y", labelpad=-8); ax.set_zlabel("z", labelpad=-8)
    ax.tick_params(labelsize=6, pad=-2)
    ax.grid(False)


if SOL:
    fig = plt.figure(figsize=(7.2, 4.4))
    ax = fig.add_subplot(projection="3d", computed_zorder=False)
    dibujar3d(ax, etiquetas=("Laser", "Placa", "Pantalla"), elev=22, azim=-62)
    ax.set_title("M1 montado (colores del CAD; el panel de MDF hace de bastidor)", fontsize=9)
    fig.tight_layout()
    fig.savefig(os.path.join(HERE, "m1_3d_conjunto.pdf"), bbox_inches="tight")

    # Despiece del núcleo: placa arriba, prisma y taco abajo, sonda hacia fuera.
    desp = {"Placa": (0, 0, 22), "Muestra": (0, 0, 40), "Termometro": (30, 0, 22), "Prisma": (0, 0, -6),
            "TacoPrisma": (0, -14, -22), "Varilla": (-8, 0, -6), "TacoVarilla": (-8, -14, -20)}
    fig = plt.figure(figsize=(7.2, 4.6))
    ax = fig.add_subplot(projection="3d", computed_zorder=False)
    dibujar3d(ax, desplaz=desp, sin=("Panel", "Pantalla", "Laser", "SoporteLaser"), etiquetas=True, elev=18, azim=-62)
    ax.set_title("Despiece del núcleo: placa (pocillo y taladro de la sonda), prisma, varilla y tacos", fontsize=9)
    fig.tight_layout()
    fig.savefig(os.path.join(HERE, "m1_3d_despiece.pdf"), bbox_inches="tight")
    print("figuras 3D: m1_3d_conjunto.pdf, m1_3d_despiece.pdf")
