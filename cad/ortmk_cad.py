# O_RTMk — conjunto óptico del refractómetro en FreeCAD, generado a partir del motor.
#
# Autor: Juan José García Gil. Desarrollado con la ayuda de Claude (Anthropic).
#
# 1) Exportar la geometría desde el motor:
#        engine/cmake-build-release/ortmk geometria --salida cad/geometria.json [--config instrumento.json]
# 2) Generar el modelo:
#        freecadcmd cad/ortmk_cad.py            (sin interfaz: escribe O_RTMk.FCStd y O_RTMk.step)
#    o en FreeCAD: Macro → Macros… → ortmk_cad.py → Ejecutar.
#    Otra geometría: variable de entorno ORTMK_GEOMETRIA=/ruta/geometria.json
#
# Coordenadas: el plano de incidencia del motor (x, y) es el plano XZ de FreeCAD (X = x, Z = y);
# el espesor del prisma va en Y. Unidades: mm. La cara de medida del prisma está en Z = 0.

import json
import math
import os

import FreeCAD as App
import Part

try:
    import FreeCADGui as Gui  # noqa: F401
    HAS_GUI = App.GuiUp
except ImportError:
    HAS_GUI = False


def _here():
    try:
        return os.path.dirname(os.path.abspath(__file__))
    except NameError:
        return os.path.join(App.getUserMacroDir(True))


HERE = _here()
GEOMETRY = os.environ.get("ORTMK_GEOMETRIA", os.path.join(HERE, "geometria.json"))
OUT_FCSTD = os.path.join(HERE, "O_RTMk.FCStd")
OUT_STEP = os.path.join(HERE, "O_RTMk.step")

# Vidrio de la lente (solo para la curvatura): N-BK7 a 589 nm.
N_LENS = 1.5168


def v3(p, y=0.0):
    """Punto 2D del motor → vector 3D de FreeCAD."""
    return App.Vector(p[0], y, p[1])


def d3(d):
    return App.Vector(d[0], 0.0, d[1])


def extrude_xz(points2d, width):
    """Polígono en el plano XZ extruido en Y, centrado en Y = 0."""
    pts = [v3(p, -width / 2) for p in points2d]
    wire = Part.makePolygon(pts + [pts[0]])
    return Part.Face(wire).extrude(App.Vector(0, width, 0))


def biconvex_lens(center, axis, diameter, focal):
    """Lente biconvexa simétrica: R = 2 (n − 1) f; espesor de borde 1 mm."""
    R = 2.0 * (N_LENS - 1.0) * focal
    h = diameter / 2.0
    sag = R - math.sqrt(max(R * R - h * h, 0.0))
    t = 2.0 * sag + 1.0
    a = d3(axis).normalize()
    c = v3(center)
    cyl = Part.makeCylinder(h, t, c - a * (t / 2.0), a)
    s1 = Part.makeSphere(R, c + a * (t / 2.0 - R))
    s2 = Part.makeSphere(R, c - a * (t / 2.0 - R))
    return cyl.common(s1).common(s2), t


def rect_xz(center, u, n, length, thickness):
    """Rectángulo en el plano XZ: largo según u y grueso según n (ambos 2D unitarios)."""
    c = center
    hu = [u[0] * length / 2, u[1] * length / 2]
    hn = [n[0] * thickness / 2, n[1] * thickness / 2]
    return [
        [c[0] - hu[0] - hn[0], c[1] - hu[1] - hn[1]],
        [c[0] + hu[0] - hn[0], c[1] + hu[1] - hn[1]],
        [c[0] + hu[0] + hn[0], c[1] + hu[1] + hn[1]],
        [c[0] - hu[0] + hn[0], c[1] - hu[1] + hn[1]],
    ]


def add(doc, name, shape, color=None, transparency=0):
    obj = doc.addObject("Part::Feature", name)
    obj.Shape = shape
    if HAS_GUI and obj.ViewObject is not None and color is not None:
        obj.ViewObject.ShapeColor = color
        obj.ViewObject.LineColor = color
        obj.ViewObject.Transparency = transparency
    return obj


def build(geo):
    doc = App.newDocument("O_RTMk")
    ins = geo["instrumento"]
    depth = geo["prisma"]["profundidad_mm"]
    solids = []

    # Prisma.
    prism = add(doc, "Prisma", extrude_xz(geo["prisma"]["poligono"], depth), (0.55, 0.80, 0.95), 55)
    prism.Label = "Prisma " + geo["prisma"]["vidrio"] + " (β = %.3f°)" % geo["prisma"]["beta_deg"]
    solids.append(prism)

    # Muestra: lámina de 1,5 mm sobre la mancha iluminada (con margen).
    poly = geo["prisma"]["poligono"]
    w = abs(poly[1][0] - poly[0][0])
    sample = Part.makeBox(0.8 * w, 0.8 * depth, 1.5, App.Vector(-0.4 * w, -0.4 * depth, 0.0))
    add(doc, "Muestra", sample, (0.20, 0.45, 1.00), 60)

    # Lente.
    lens_shape, t = biconvex_lens(geo["lente"]["centro"], geo["lente"]["eje"], geo["lente"]["apertura_mm"], geo["lente"]["focal_mm"])
    lens = add(doc, "Lente", lens_shape, (0.75, 0.95, 0.85), 40)
    lens.Label = "Lente f = %.1f mm, Ø %.1f mm" % (geo["lente"]["focal_mm"], geo["lente"]["apertura_mm"])
    solids.append(lens)

    # Sensor lineal: zona activa (rojo) sobre un encapsulado.
    s = geo["sensor"]
    L = s["longitud_activa_mm"]
    pkg_c = [s["centro"][0] + s["normal"][0] * 0.75, s["centro"][1] + s["normal"][1] * 0.75]
    pkg = extrude_xz(rect_xz(pkg_c, s["direccion_pixeles"], s["normal"], L + 12.0, 1.5), 10.0)
    sensor = add(doc, "Sensor", pkg, (0.15, 0.15, 0.15))
    sensor.Label = "Sensor " + s["modelo"]
    active = extrude_xz(rect_xz(s["centro"], s["direccion_pixeles"], s["normal"], L, 0.05), 0.2)
    add(doc, "Sensor_zona_activa", active, (0.9, 0.1, 0.1))
    solids.append(sensor)

    # LED (Ø 5 mm) con cúpula, apuntando al prisma.
    led = geo["led"]
    a = d3(led["eje"]).normalize()  # del prisma hacia el LED
    base = v3(led["posicion"])
    body = Part.makeCylinder(2.5, 6.0, base, a)
    dome = Part.makeSphere(2.5, base)
    led_shape = body.fuse(dome)
    add(doc, "LED", led_shape, (1.0, 0.85, 0.1))
    solids.append(doc.getObject("LED"))

    # Rayos de ejemplo (n mínimo, centro, n máximo).
    colors = [(0.0, 0.3, 1.0), (0.0, 0.7, 0.0), (1.0, 0.0, 0.0)]
    group = doc.addObject("App::DocumentObjectGroup", "Rayos")
    for k, ray in enumerate(geo["rayos"]):
        pts = [v3(p) for p in ray["puntos"]]
        obj = add(doc, "Rayo_%d" % k, Part.makePolygon(pts), colors[k % 3])
        obj.Label = "Rayo n = %.4f (θ = %.3f°)" % (ray["n"], ray["theta_deg"])
        if HAS_GUI and obj.ViewObject is not None:
            obj.ViewObject.LineWidth = 2
        group.addObject(obj)

    # Hoja de parámetros.
    try:
        sheet = doc.addObject("Spreadsheet::Sheet", "Parametros")
        rows = [
            ("Vidrio del prisma", geo["prisma"]["vidrio"]),
            ("beta (deg)", geo["prisma"]["beta_deg"]),
            ("Ancho cara de medida (mm)", ins["prisma"]["ancho_mm"]),
            ("Alto del prisma (mm)", ins["prisma"]["alto_mm"]),
            ("Espesor del prisma (mm)", depth),
            ("Focal (mm)", geo["lente"]["focal_mm"]),
            ("Apertura lente (mm)", geo["lente"]["apertura_mm"]),
            ("Distancia cara-lente (mm)", ins["lente"]["distancia_mm"]),
            ("Eje lente psi_a (deg)", ins["lente"]["eje_deg"]),
            ("Sensor", s["modelo"]),
            ("Pixeles", ins["sensor"]["pixeles"]),
            ("Paso (um)", ins["sensor"]["paso_um"]),
            ("Longitud de onda (nm)", ins["fuente"]["centro_nm"]),
            ("Rango n", "%.4f - %.4f" % (ins["rango"]["n_min"], ins["rango"]["n_max"])),
        ]
        sheet.set("A1", "Parámetro")
        sheet.set("B1", "Valor")
        for i, (k, v) in enumerate(rows, start=2):
            sheet.set("A%d" % i, k)
            sheet.set("B%d" % i, str(v) if isinstance(v, str) else "%.6g" % v)
    except Exception as exc:  # módulo Spreadsheet no disponible
        App.Console.PrintWarning("O_RTMk: sin hoja de parámetros (%s)\n" % exc)

    doc.recompute()
    return doc, solids


def main():
    if not os.path.exists(GEOMETRY):
        raise SystemExit("O_RTMk: no existe %s; ejecute antes «ortmk geometria --salida %s»" % (GEOMETRY, GEOMETRY))
    with open(GEOMETRY, encoding="utf-8") as f:
        geo = json.load(f)
    doc, solids = build(geo)
    doc.saveAs(OUT_FCSTD)
    try:
        import Import

        Import.export(solids + [doc.getObject("Muestra")], OUT_STEP)
    except Exception as exc:
        App.Console.PrintWarning("O_RTMk: no se exportó STEP (%s)\n" % exc)
    App.Console.PrintMessage("O_RTMk: %s y %s\n" % (OUT_FCSTD, OUT_STEP))
    if HAS_GUI:
        import FreeCADGui

        FreeCADGui.SendMsgToActiveView("ViewFit")
        FreeCADGui.activeDocument().activeView().viewFront()


main()
