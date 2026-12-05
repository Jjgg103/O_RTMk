# O_RTMk — exporta un diseño de FreeCAD al JSON que lee el motor (CAD → motor).
#
# Autor: Juan José García Gil. Desarrollado con la ayuda de Claude (Anthropic).
#
#   ORTMK_FCSTD=modelos/M1_minimo/cad/M1_minimo.FCStd freecadcmd modelos/M1_minimo/cad/exportar_diseno.py
#   (por defecto lee M1_minimo.FCStd y escribe diseno.json en la carpeta del modelo)
#   En FreeCAD con el documento abierto: Macro → Ejecutar (exporta el documento activo).
#
# Se exporta lo que hay en el CAD, no los parámetros de partida: la sección real de cada pieza por
# el plano y = 0, su profundidad efectiva (volumen / área de la sección), y la posición y orientación del láser, la varilla, la pantalla y
# la sonda. Cada objeto se identifica por su propiedad OrtmkRol (prisma, muestra, base, termometro,
# laser, varilla, pantalla, soporte, panel) y su material por OrtmkMaterial. Para la vista 3D de la
# interfaz y la plantilla de montaje se exporta además la malla, las aristas, la silueta y el color.

import json
import math
import os

import FreeCAD as App

try:
    HERE = os.path.dirname(os.path.abspath(__file__))
except NameError:
    HERE = App.getUserMacroDir(True)
SRC = os.environ.get("ORTMK_FCSTD", os.path.join(HERE, "M1_minimo.FCStd"))
DST = os.environ.get("ORTMK_DISENO", os.path.join(os.path.dirname(HERE), "diseno.json"))

BODIES = ("prisma", "muestra", "base", "termometro")


def r6(x):
    return round(float(x), 6)


def p2(v):
    return [r6(v.x), r6(v.z)]


def section(shape):
    """Polígonos de la sección por y = 0 (x, z)."""
    polys = []
    for w in shape.slice(App.Vector(0, 1, 0), 0.0):
        pts = w.discretize(Deflection=0.01)
        poly = [p2(p) for p in pts]
        if len(poly) > 1 and math.dist(poly[0], poly[-1]) < 1e-6:
            poly.pop()
        # Quita puntos repetidos consecutivos.
        clean = []
        for q in poly:
            if not clean or math.dist(q, clean[-1]) > 1e-6:
                clean.append(q)
        if len(clean) >= 3:
            polys.append(clean)
    return polys


def malla(o):
    """Malla de triángulos, aristas (polilíneas) y silueta en el plano medio de la pieza, para la vista 3D."""
    sh = o.Shape
    pts, tris = sh.tessellate(0.15)
    aristas = []
    for e in sh.Edges:
        try:
            d = e.discretize(Deflection=0.1)
        except Exception:
            continue
        if len(d) >= 2:
            aristas.append([[r6(q.x), r6(q.y), r6(q.z)] for q in d])
    bb = sh.BoundBox
    silueta = []
    for w in sh.slice(App.Vector(0, 1, 0), (bb.YMin + bb.YMax) / 2):
        q = [p2(x) for x in w.discretize(Deflection=0.05)]
        if len(q) >= 3:
            silueta.append(q)
    return {
        "nombre": o.Label, "rol": o.OrtmkRol, "material": getattr(o, "OrtmkMaterial", ""),
        "color": getattr(o, "OrtmkColor", "#cccccc"), "alfa": getattr(o, "OrtmkAlfa", 1.0),
        "descripcion": getattr(o, "OrtmkDescripcion", ""),
        "vertices": [[r6(q.x), r6(q.y), r6(q.z)] for q in pts], "triangulos": [list(t) for t in tris],
        "aristas": aristas, "silueta_xz": silueta,
        "volumen_mm3": r6(sh.Volume),
        "caja": [r6(bb.XMin), r6(bb.YMin), r6(bb.ZMin), r6(bb.XMax), r6(bb.YMax), r6(bb.ZMax)],
    }


def area_poligono(p):
    return abs(sum(p[i - 1][0] * p[i][1] - p[i][0] * p[i - 1][1] for i in range(len(p)))) / 2


def main():
    doc = App.ActiveDocument if (App.GuiUp and App.ActiveDocument) else App.openDocument(SRC)
    doc.recompute()
    out = {"modelo": doc.Name, "fuente_cad": os.path.basename(doc.FileName or SRC), "unidades": "mm", "piezas": [],
           "solidos3d": []}
    for o in doc.Objects:
        rol = getattr(o, "OrtmkRol", None)
        if not rol:
            continue
        sh = o.Shape
        out["solidos3d"].append(malla(o))
        if rol in BODIES:
            polys = section(sh)
            if not polys:
                raise SystemExit("exportar: «%s» no corta el plano y = 0" % o.Label)
            # Profundidad efectiva = volumen real / área de la sección: el modelo 2D del motor conserva así la masa
            # y la capacidad calorífica de la pieza aunque no sea un prisma recto en y (pocillo, cilindros…).
            area = sum(area_poligono(p) for p in polys)
            out["piezas"].append({
                "nombre": o.Label, "rol": rol, "material": o.OrtmkMaterial,
                "profundidad_mm": r6(sh.Volume / area), "extension_y_mm": r6(sh.BoundBox.YLength),
                "volumen_mm3": r6(sh.Volume), "area_seccion_mm2": r6(area), "poligonos": polys,
            })
        if rol == "termometro":
            out["termometro"] = {
                "punta": p2(o.Placement.Base),
                "exactitud_C": o.OrtmkExactitud_C, "resolucion_C": o.OrtmkResolucion_C, "tau_s": o.OrtmkTau_s,
            }
        elif rol == "laser":
            axis = o.Placement.Rotation.multVec(App.Vector(0, 0, 1))
            front = o.Placement.Base + axis * float(o.Height)
            n = math.hypot(axis.x, axis.z)
            out["laser"] = {
                "origen": p2(front), "direccion": [r6(axis.x / n), r6(axis.z / n)],
                "longitud_onda_nm": o.OrtmkLongitudOnda_nm, "potencia_mW": o.OrtmkPotencia_mW,
                "diametro_haz_mm": o.OrtmkDiametroHaz_mm, "polarizacion_deg": o.OrtmkPolarizacion_deg,
                "tolerancia_longitud_onda_nm": o.OrtmkToleranciaLongitudOnda_nm,
                "divergencia_mrad": getattr(o, "OrtmkDivergencia_mrad", 1.0),
            }
        elif rol == "varilla":
            out["varilla"] = {"centro": p2(o.Placement.Base), "radio_mm": r6(o.Radius), "material": o.OrtmkMaterial}
        elif rol == "pantalla":
            u = o.Placement.Rotation.multVec(App.Vector(1, 0, 0))
            n = math.hypot(u.x, u.z)
            out["pantalla"] = {
                "origen": p2(o.Placement.Base), "direccion": [r6(u.x / n), r6(u.z / n)],
                "longitud_mm": r6(o.Length), "resolucion_mm": o.OrtmkResolucion_mm,
                "juicio_borde_mm": getattr(o, "OrtmkJuicio_mm", 0.5),
            }
    sheet = doc.getObject("Parametros")
    if sheet:
        params = {}
        for r in range(2, 200):
            k = sheet.getContents("A%d" % r).lstrip("'")
            if not k:
                break
            v = sheet.get("B%d" % r)
            params[k] = float(v) if hasattr(v, "Value") or isinstance(v, (int, float)) else str(v)
        out["parametros"] = params
    for k in ("laser", "pantalla"):
        if k not in out:
            raise SystemExit("exportar: falta un objeto con OrtmkRol = «%s»" % k)
    with open(DST, "w", encoding="utf-8") as f:
        json.dump(out, f, indent=1, ensure_ascii=False)
    App.Console.PrintMessage("exportar: %s → %s (%d piezas, %d sólidos 3D, %d triángulos)\n" % (
        out["fuente_cad"], DST, len(out["piezas"]), len(out["solidos3d"]), sum(len(x["triangulos"]) for x in out["solidos3d"])))


main()
