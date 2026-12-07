"""Dibuja las etiquetas sobre los fotogramas que renderiza Blender (raw_*.jpg → final_*.jpg).

python3 componer.py <carpeta del modelo> <carpeta de fotogramas> [procesos]

Para cada pieza del recorrido: una línea fina sale de la pieza y se despliega hasta su nombre (con la punta en el
nombre); después aparecen el material y la función. Arriba a la izquierda va el nombre del modelo y abajo, cuántas
piezas van del recorrido. Las líneas se dibujan al doble de tamaño y se reducen: así salen suavizadas.
"""
import glob
import json
import math
import os
import sys
from multiprocessing import Pool

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import plan as P  # noqa: E402

AQUI = os.path.dirname(os.path.abspath(__file__))
SS = 2  # supermuestreo de la capa de etiquetas


def fuente(peso, tam):
    for ruta in (os.path.join(AQUI, "fuentes", f"Inter-{peso}.ttf"),
                 "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf" if peso != "Regular"
                 else "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"):
        if os.path.exists(ruta):
            return ImageFont.truetype(ruta, int(round(tam)))
    return ImageFont.load_default()


K = P.ALTO / 1080 * SS
F_MODELO = fuente("SemiBold", 34 * K)
F_SUB = fuente("Regular", 19 * K)
F_TITULO = fuente("SemiBold", 40 * K)
F_ETQ = fuente("SemiBold", 15 * K)
F_MAT = fuente("Medium", 24 * K)
F_TEXTO = fuente("Regular", 23 * K)
F_CONT = fuente("Medium", 20 * K)

BLANCO = (245, 246, 247)
GRIS = (150, 156, 164)
ACENTO = (150, 205, 255)
TEXTO = (214, 218, 222)
X0 = 1170 * K / SS * SS          # borde izquierdo del panel (en la capa a doble tamaño)
ANCHO_PANEL = 650 * K
MARGEN = 26 * K


def envolver(texto, f, ancho, max_lineas=8):
    palabras, lineas, linea = texto.split(), [], ""
    for p in palabras:
        prueba = (linea + " " + p).strip()
        if f.getlength(prueba) <= ancho:
            linea = prueba
        else:
            lineas.append(linea)
            linea = p
    if linea:
        lineas.append(linea)
    if len(lineas) > max_lineas:
        lineas = lineas[:max_lineas]
        while f.getlength(lineas[-1] + " …") > ancho and " " in lineas[-1]:
            lineas[-1] = lineas[-1].rsplit(" ", 1)[0]
        lineas[-1] += " …"
    return lineas


def con_alfa(color, a):
    return (*color, int(round(255 * max(0.0, min(1.0, a)))))


def panel(g, centro_y):
    """Geometría y líneas del panel de la etiqueta de un grupo."""
    interior = ANCHO_PANEL - 2 * MARGEN
    tit = envolver(g["titulo"], F_TITULO, interior, 2)
    mat = envolver(g["material"], F_MAT, interior, 2)
    txt = envolver(g["texto"], F_TEXTO, interior, 8)
    alto_tit = F_TITULO.size * 1.18
    alto = (MARGEN + len(tit) * alto_tit + 16 * K + F_ETQ.size * 1.6 + len(mat) * F_MAT.size * 1.3 + 14 * K
            + F_ETQ.size * 1.6 + len(txt) * F_TEXTO.size * 1.38 + MARGEN)
    y0 = max(150 * K, min(P.ALTO * SS - 90 * K - alto, centro_y - alto / 2))
    return dict(x0=X0, y0=y0, alto=alto, tit=tit, mat=mat, txt=txt, alto_tit=alto_tit)


def dibujar_panel(d, pn, a):
    x0, y0 = pn["x0"], pn["y0"]
    d.rounded_rectangle([x0, y0, x0 + ANCHO_PANEL, y0 + pn["alto"]], radius=14 * K,
                        fill=con_alfa((17, 18, 20), 0.74 * a), outline=con_alfa((255, 255, 255), 0.10 * a), width=max(1, int(K)))
    x, y = x0 + MARGEN, y0 + MARGEN
    for linea in pn["tit"]:
        d.text((x, y), linea, font=F_TITULO, fill=con_alfa(BLANCO, a))
        y += pn["alto_tit"]
    y += 6 * K
    d.line([x, y, x + ANCHO_PANEL - 2 * MARGEN, y], fill=con_alfa((255, 255, 255), 0.16 * a), width=max(1, int(K)))
    y += 10 * K
    d.text((x, y), "MATERIAL", font=F_ETQ, fill=con_alfa(GRIS, a))
    y += F_ETQ.size * 1.6
    for linea in pn["mat"]:
        d.text((x, y), linea, font=F_MAT, fill=con_alfa(ACENTO, a))
        y += F_MAT.size * 1.3
    y += 14 * K
    d.text((x, y), "FUNCIÓN Y DETALLES", font=F_ETQ, fill=con_alfa(GRIS, a))
    y += F_ETQ.size * 1.6
    for linea in pn["txt"]:
        d.text((x, y), linea, font=F_TEXTO, fill=con_alfa(TEXTO, a))
        y += F_TEXTO.size * 1.38


def dibujar_flecha(d, ancla, destino, avance, a_texto):
    """Línea fina desde la pieza hasta el nombre, con un codo horizontal y la punta en el nombre."""
    ax, ay = ancla
    px, py = destino
    codo = (px - 70 * K, py)
    tramos = [((ax, ay), codo), (codo, (px, py))]
    largos = [math.dist(*t) for t in tramos]
    total = sum(largos) or 1.0
    falta = avance * total
    col = con_alfa((235, 238, 242), 0.95)
    ancho = max(1, int(round(1.6 * K)))
    for (p, q), L in zip(tramos, largos):
        if falta <= 0:
            break
        f = min(1.0, falta / L) if L > 0 else 1.0
        d.line([p, (p[0] + (q[0] - p[0]) * f, p[1] + (q[1] - p[1]) * f)], fill=col, width=ancho)
        falta -= L
    # punto en la pieza
    r = 4.5 * K
    d.ellipse([ax - r, ay - r, ax + r, ay + r], fill=col)
    r2 = 9 * K
    d.ellipse([ax - r2, ay - r2, ax + r2, ay + r2], outline=con_alfa((235, 238, 242), 0.45), width=ancho)
    # punta de flecha apuntando al nombre, cuando la línea llega
    if avance > 0.97:
        s = 11 * K
        d.polygon([(px, py), (px - s, py - s * 0.55), (px - s, py + s * 0.55)], fill=col)


def componer(args):
    carpeta_modelo, carpeta, f, anclas = args
    plan = _plan(carpeta_modelo)
    t = f / P.FPS
    base = Image.open(os.path.join(carpeta, f"raw_{f:05d}.jpg")).convert("RGBA")
    capa = Image.new("RGBA", (base.width * SS, base.height * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(capa)

    # nombre del modelo (siempre), con entrada suave
    a = P._suave(t / 1.2)
    d.text((44 * K, 36 * K), plan.nombre, font=F_MODELO, fill=con_alfa(BLANCO, a))
    d.text((46 * K, 36 * K + F_MODELO.size * 1.25), "O_RTMk · vista explosionada", font=F_SUB, fill=con_alfa(GRIS, a))

    k, fase, u = plan.tramo(t)
    if fase in ("viaje", "fijo"):
        d.text((46 * K, P.ALTO * SS - 64 * K), f"Pieza {k + 1} de {len(plan.recorrido)}", font=F_CONT,
               fill=con_alfa(GRIS, 0.9))

    et = plan.etiqueta(t)
    if et is not None:
        g, avance, a_txt = et
        an = anclas.get(str(f))
        cy = (an[1] * SS) if an else P.ALTO * SS / 2
        pn = panel(g, cy)
        destino = (pn["x0"] - 14 * K, pn["y0"] + MARGEN + F_TITULO.size * 0.62)
        if an and an[2] and avance > 0:
            dibujar_flecha(d, (an[0] * SS, an[1] * SS), destino, avance, a_txt)
        if a_txt > 0:
            dibujar_panel(d, pn, a_txt)

    capa = capa.resize(base.size, Image.LANCZOS)
    Image.alpha_composite(base, capa).convert("RGB").save(os.path.join(carpeta, f"final_{f:05d}.jpg"), quality=93)
    return f


_cache = {}


def _plan(c):
    if c not in _cache:
        _cache[c] = P.Plan(c)
    return _cache[c]


def main():
    carpeta_modelo, carpeta = sys.argv[1], sys.argv[2]
    procesos = int(sys.argv[3]) if len(sys.argv) > 3 else max(1, (os.cpu_count() or 2) - 2)
    anclas = {}
    for ruta in glob.glob(os.path.join(carpeta, "ancla_*.json")):
        anclas.update(json.load(open(ruta)))
    fotos = sorted(int(os.path.basename(r)[4:9]) for r in glob.glob(os.path.join(carpeta, "raw_*.jpg")))
    pend = [f for f in fotos if not os.path.exists(os.path.join(carpeta, f"final_{f:05d}.jpg"))]
    with Pool(procesos) as pool:
        for _ in pool.imap_unordered(componer, [(carpeta_modelo, carpeta, f, anclas) for f in pend], chunksize=8):
            pass
    print("COMPONER_OK", len(pend))


if __name__ == "__main__":
    main()
