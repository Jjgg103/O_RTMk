"""O_RTMk — vista 3D de un diseño (malla «solidos3d» de diseno.json) con matplotlib, con los colores del CAD.

    from figuras3d import dibujar3d
    dibujar3d(ax, d["solidos3d"], etiquetas=("Laser", "Placa"), fondo=("panel", "electronica"))
"""
import matplotlib
import numpy as np
from mpl_toolkits.mplot3d.art3d import Poly3DCollection


def dibujar3d(ax, solidos, desplaz=None, sin=(), etiquetas=False, elev=24, azim=-58, fondo=("panel",)):
    """ax: ejes 3D creados con computed_zorder=False. «fondo»: roles que se dibujan primero (quedan detrás)."""
    luz = np.array([-0.35, -0.55, 0.75])
    luz /= np.linalg.norm(luz)
    orden = sorted(solidos, key=lambda s: fondo.index(s["rol"]) if s["rol"] in fondo else len(fondo))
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
        ax.add_collection3d(Poly3DCollection(tri, facecolors=np.c_[cols, np.full(len(cols), alfa)], edgecolors="none", zorder=zo))
        if etiquetas and s["rol"] != "panel" and (etiquetas is True or s["nombre"] in etiquetas):
            c = (v.min(0) + v.max(0)) / 2
            ax.text(c[0], c[1], v[:, 2].max() + 4, s["nombre"], fontsize=6.5, ha="center",
                    bbox=dict(boxstyle="round,pad=0.15", fc="white", ec="0.6", lw=0.4, alpha=0.85), zorder=100)
    todos = np.vstack([np.array(s["vertices"]) + (np.array(desplaz[s["nombre"]]) if desplaz and s["nombre"] in desplaz else 0)
                       for s in solidos if s["nombre"] not in sin])
    mn, mx = todos.min(0), todos.max(0)
    ax.set_xlim(mn[0], mx[0]); ax.set_ylim(mn[1], mx[1]); ax.set_zlim(mn[2], mx[2])
    ax.set_box_aspect(mx - mn)
    ax.view_init(elev=elev, azim=azim)
    ax.set_xlabel("x (mm)", labelpad=-6); ax.set_ylabel("y", labelpad=-8); ax.set_zlabel("z", labelpad=-8)
    ax.tick_params(labelsize=6, pad=-2)
    ax.grid(False)
