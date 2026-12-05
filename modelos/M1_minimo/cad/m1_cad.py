# O_RTMk — Modelo M1 (mínimo): construye el CAD paramétrico en FreeCAD.
#
# Autor: Juan José García Gil. Desarrollado con la ayuda de Claude (Anthropic).
#
#   freecadcmd modelos/M1_minimo/cad/m1_cad.py        (sin colores en el .FCStd: no hay vista)
#   freecad modelos/M1_minimo/cad/m1_cad.py           (con colores y STEP en color;
#                                                     se cierra solo; ORTMK_SALIR=0 lo deja abierto)
#
# Lee parametros_m1.json, crea la hoja «Parametros» y las piezas con sus cotas ligadas a la hoja
# (cambiar una cota en FreeCAD y recalcular actualiza la pieza). Las posiciones del láser, la
# varilla y la pantalla se calculan aquí con óptica de rayos para que el abanico llegue a la
# muestra y a la pantalla; después se pueden mover a mano en FreeCAD. El motor no usa estos
# cálculos: lee lo que haya en el CAD a través de exportar_diseno.py.
#
# Sistema de coordenadas: X horizontal, Z vertical, plano de incidencia y = 0; la cara de medida
# del prisma está en Z = 0 (el prisma cuelga por debajo, con el vértice hacia abajo).

import json
import math
import os

import FreeCAD as App
import Part  # noqa: F401  (registra los tipos Part::*)

try:
    HERE = os.path.dirname(os.path.abspath(__file__))
except NameError:
    HERE = App.getUserMacroDir(True)
PARAMS = os.environ.get("ORTMK_PARAMETROS", os.path.join(HERE, "parametros_m1.json"))
OUT = os.environ.get("ORTMK_FCSTD", os.path.join(HERE, "M1_minimo.FCStd"))

# Sellmeier (catálogo Schott) solo para colocar el láser y la pantalla.
SELLMEIER = {
    "N-BK7": ((1.03961212, 0.231792344, 1.01046945), (0.00600069867, 0.0200179144, 103.560653)),
    "N-SF11": ((1.73759695, 0.313747346, 1.89878101), (0.013188707, 0.0623068142, 155.23629)),
}


def n_glass(name, lam_um):
    B, C = SELLMEIER.get(name, SELLMEIER["N-BK7"])
    l2 = lam_um * lam_um
    return math.sqrt(1 + sum(b * l2 / (l2 - c) for b, c in zip(B, C)))


def unit(v):
    n = math.hypot(v[0], v[1])
    return (v[0] / n, v[1] / n)


def refract(d, N, n1, n2):
    """d: dirección; N: normal hacia el lado de incidencia."""
    eta = n1 / n2
    ci = -(N[0] * d[0] + N[1] * d[1])
    k = 1 - eta * eta * (1 - ci * ci)
    if k < 0:
        return None
    return unit((eta * d[0] + (eta * ci - math.sqrt(k)) * N[0], eta * d[1] + (eta * ci - math.sqrt(k)) * N[1]))


def intersect(p, d, a, b):
    e = (b[0] - a[0], b[1] - a[1])
    den = d[0] * e[1] - d[1] * e[0]
    ap = (a[0] - p[0], a[1] - p[1])
    t = (ap[0] * e[1] - ap[1] * e[0]) / den
    return (p[0] + t * d[0], p[1] + t * d[1])


def layout(P):
    """Posiciones ópticas (2D, plano xz) a partir de los parámetros."""
    a = P["lado_prisma"]
    h = a * math.sqrt(3) / 2
    lam = P["longitud_onda_nm"] * 1e-3
    npr = n_glass(P["material_prisma"], lam)
    A, B, Cc = (-a / 2, 0.0), (0.0, -h), (a / 2, 0.0)
    nL = unit((-math.sqrt(3) / 2, -0.5))  # normal exterior de la cara izquierda
    nR = unit((math.sqrt(3) / 2, -0.5))   # normal exterior de la cara derecha

    th = math.radians(P["theta_central"])
    back = (-math.sin(th), -math.cos(th))           # rayo interno, hacia atrás desde (0, 0)
    E = intersect((0, 0), back, A, B)                # punto de entrada del rayo central
    eb = refract(back, (-nL[0], -nL[1]), npr, 1.0)   # dirección exterior (hacia atrás)
    rod = (E[0] + eb[0] * P["distancia_varilla"], E[1] + eb[1] * P["distancia_varilla"])
    aperture = (rod[0] + eb[0] * P["distancia_laser"], rod[1] + eb[1] * P["distancia_laser"])
    beam = (-eb[0], -eb[1])

    # Rayos de salida para el rango de diseño (reflejados en el centro de la cara de medida).
    exits = []
    for n in (P["n_min_diseno"], P["n_max_diseno"]):
        t = math.asin(n / npr)
        d = (math.sin(t), -math.cos(t))
        X = intersect((0, 0), d, Cc, B)
        o = refract(d, (-nR[0], -nR[1]), npr, 1.0)
        exits.append((X, o))
    mid_dir = unit((exits[0][1][0] + exits[1][1][0], exits[0][1][1] + exits[1][1][1]))
    mid_pt = ((exits[0][0][0] + exits[1][0][0]) / 2, (exits[0][0][1] + exits[1][0][1]) / 2)
    Dp = P["distancia_pantalla"]
    center = (mid_pt[0] + mid_dir[0] * Dp, mid_pt[1] + mid_dir[1] * Dp)
    u = (-mid_dir[1], mid_dir[0])  # perpendicular al rayo medio
    # Puntos de llegada de los extremos sobre la recta de la pantalla.
    hits = []
    for X, o in exits:
        q = intersect(X, o, center, (center[0] + u[0], center[1] + u[1]))
        hits.append(((q[0] - center[0]) * u[0] + (q[1] - center[1]) * u[1]))
    if hits[1] < hits[0]:  # que s crezca con n
        u = (-u[0], -u[1])
        hits = [-x for x in hits]
    s0 = hits[0] - P["margen_pantalla"]
    length = (hits[1] - hits[0]) + 2 * P["margen_pantalla"]
    origin = (center[0] + u[0] * s0, center[1] + u[1] * s0)
    return dict(aperture=aperture, beam=beam, rod=rod, screen_origin=origin, screen_u=u, screen_len=length,
                n_prism=npr, entry=E)


# Color (#rrggbb) y opacidad de cada papel: se guardan como propiedades del objeto (las lee el
# exportador y la interfaz) y, con la interfaz de FreeCAD, también en la vista.
COLORES = {
    "prisma": ("#7fd3ff", 0.45), "muestra": ("#2f6fff", 0.75), "base": ("#b8bec8", 1.0),
    "termometro": ("#5d6168", 1.0), "varilla": ("#9ff0d0", 0.55), "laser": ("#c0392b", 1.0),
    "pantalla": ("#f4f1e8", 1.0), "soporte": ("#c8a06a", 1.0), "panel": ("#e2c79b", 1.0),
}


def prop(obj, kind, name, value, doc="O_RTMk"):
    obj.addProperty(kind, name, "O_RTMk", doc)
    setattr(obj, name, value)


def tag(obj, rol, material="", descripcion=""):
    prop(obj, "App::PropertyString", "OrtmkRol", rol, "papel de la pieza para el motor")
    prop(obj, "App::PropertyString", "OrtmkMaterial", material, "material (catálogo del motor)")
    color, alfa = COLORES.get(rol, ("#cccccc", 1.0))
    prop(obj, "App::PropertyString", "OrtmkColor", color, "color para la interfaz")
    prop(obj, "App::PropertyFloat", "OrtmkAlfa", alfa, "opacidad (0–1) para la interfaz")
    prop(obj, "App::PropertyString", "OrtmkDescripcion", descripcion, "qué es y cómo se fabrica")


def rot_y_for(u):
    """Rotación alrededor de Y que lleva el eje X local a la dirección 2D u = (ux, uz)."""
    ang = math.degrees(math.atan2(-u[1], u[0]))
    return App.Rotation(App.Vector(0, 1, 0), ang)


def rot_z_to(d):
    """Rotación que lleva el eje Z local a la dirección 2D d = (dx, dz)."""
    return App.Rotation(App.Vector(0, 0, 1), App.Vector(d[0], 0, d[1]))


def build(P):
    doc = App.newDocument("M1_minimo")
    sheet = doc.addObject("Spreadsheet::Sheet", "Parametros")
    row = 1
    sheet.set("A1", "Parámetro")
    sheet.set("B1", "Valor")
    for k, v in P.items():
        if k.startswith("_"):
            continue
        row += 1
        sheet.set("A%d" % row, k)
        if isinstance(v, str):
            sheet.set("B%d" % row, "'" + v)
        else:
            sheet.set("B%d" % row, str(v))
            sheet.setAlias("B%d" % row, k)
    doc.recompute()
    L = layout(P)
    S = "Parametros."

    # Prisma equilátero (cuña con la arista superior colapsada), vértice hacia abajo.
    pr = doc.addObject("Part::Wedge", "Prisma")
    for k, e in {
        "Xmin": "-%slado_prisma / 2" % S, "Xmax": "%slado_prisma / 2" % S,
        "Ymin": "0", "Ymax": "%slado_prisma * sqrt(3) / 2" % S,
        "Zmin": "-%sprof_prisma / 2" % S, "Zmax": "%sprof_prisma / 2" % S,
        "X2min": "0", "X2max": "0",
        "Z2min": "-%sprof_prisma / 2" % S, "Z2max": "%sprof_prisma / 2" % S,
    }.items():
        pr.setExpression(k, e)
    pr.Placement = App.Placement(App.Vector(0, 0, 0), App.Rotation(App.Vector(1, 0, 0), -90))
    tag(pr, "prisma", P["material_prisma"], "Prisma equilátero de vidrio óptico comprado; la cara superior es la cara de medida")

    # Placa con pocillo y taladro para la sonda del termómetro.
    box = doc.addObject("Part::Box", "PlacaBruta")
    box.setExpression("Length", S + "ancho_placa")
    box.setExpression("Width", S + "prof_placa")
    box.setExpression("Height", S + "espesor_placa")
    box.setExpression(".Placement.Base.x", "-%sancho_placa / 2" % S)
    box.setExpression(".Placement.Base.y", "-%sprof_placa / 2" % S)
    well = doc.addObject("Part::Cylinder", "Pozo")
    well.setExpression("Radius", S + "diametro_pozo / 2")
    well.setExpression("Height", S + "espesor_placa")
    tip_x = P["diametro_pozo"] / 2 + P["pared_sonda"]
    hole = doc.addObject("Part::Cylinder", "Taladro")
    hole.setExpression("Radius", S + "diametro_sonda / 2 + 0.1")
    hole.setExpression("Height", S + "ancho_placa")
    hole.Placement = App.Placement(App.Vector(tip_x, 0, P["espesor_placa"] / 2), App.Rotation(App.Vector(0, 1, 0), 90))
    hole.setExpression(".Placement.Base.x", S + "diametro_pozo / 2 + " + S + "pared_sonda")
    hole.setExpression(".Placement.Base.z", S + "espesor_placa / 2")
    cut1 = doc.addObject("Part::Cut", "PlacaConPozo")
    cut1.Base, cut1.Tool = box, well
    plate = doc.addObject("Part::Cut", "Placa")
    plate.Base, plate.Tool = cut1, hole
    tag(plate, "base", P["material_placa"], "Placa de aluminio con el pocillo pasante (la muestra queda directamente sobre el prisma) y el taladro de la sonda")

    # Muestra en el pocillo.
    smp = doc.addObject("Part::Cylinder", "Muestra")
    smp.setExpression("Radius", S + "diametro_pozo / 2")
    smp.setExpression("Height", S + "altura_muestra")
    tag(smp, "muestra", "muestra", "Líquido a medir: llena el pocillo y moja la cara de medida")

    # Sonda del termómetro (la punta es el origen del cilindro).
    probe = doc.addObject("Part::Cylinder", "Termometro")
    probe.setExpression("Radius", S + "diametro_sonda / 2")
    probe.setExpression("Height", S + "longitud_sonda")
    probe.Placement = App.Placement(App.Vector(tip_x, 0, P["espesor_placa"] / 2), App.Rotation(App.Vector(0, 1, 0), 90))
    probe.setExpression(".Placement.Base.x", S + "diametro_pozo / 2 + " + S + "pared_sonda")
    probe.setExpression(".Placement.Base.z", S + "espesor_placa / 2")
    tag(probe, "termometro", P["material_sonda"], "Sonda de acero del termómetro digital, metida en el taladro lateral de la placa")
    prop(probe, "App::PropertyFloat", "OrtmkExactitud_C", P["termometro_exactitud_C"])
    prop(probe, "App::PropertyFloat", "OrtmkResolucion_C", P["termometro_resolucion_C"])
    prop(probe, "App::PropertyFloat", "OrtmkTau_s", P["termometro_tau_s"])

    # Varilla de vidrio (eje y): abre el haz en abanico.
    rod = doc.addObject("Part::Cylinder", "Varilla")
    rod.setExpression("Radius", S + "radio_varilla")
    rod.setExpression("Height", S + "prof_prisma")
    rod.Placement = App.Placement(App.Vector(L["rod"][0], -P["prof_prisma"] / 2, L["rod"][1]), App.Rotation(App.Vector(1, 0, 0), -90))
    tag(rod, "varilla", P["material_varilla"], "Trozo de varilla de vidrio: abre el haz del láser en abanico")

    # Láser (puntero): cilindro cuyo extremo delantero es la salida del haz.
    las = doc.addObject("Part::Cylinder", "Laser")
    las.Radius = 6.0
    las.Height = 35.0
    back = (L["aperture"][0] - L["beam"][0] * 35.0, L["aperture"][1] - L["beam"][1] * 35.0)
    las.Placement = App.Placement(App.Vector(back[0], 0, back[1]), rot_z_to(L["beam"]))
    tag(las, "laser", "", "Puntero láser rojo de 5 mW, sujeto con bridas a su soporte")
    prop(las, "App::PropertyFloat", "OrtmkLongitudOnda_nm", P["longitud_onda_nm"])
    prop(las, "App::PropertyFloat", "OrtmkToleranciaLongitudOnda_nm", P["tolerancia_longitud_onda_nm"])
    prop(las, "App::PropertyFloat", "OrtmkPotencia_mW", P["potencia_laser_mW"])
    prop(las, "App::PropertyFloat", "OrtmkDiametroHaz_mm", P["diametro_haz"])
    prop(las, "App::PropertyFloat", "OrtmkPolarizacion_deg", P["polarizacion_deg"])
    prop(las, "App::PropertyFloat", "OrtmkDivergencia_mrad", P["divergencia_mrad"])

    # Pantalla (cartulina con regla): el eje X local es la regla y el origen de la pieza es su cero.
    scr = doc.addObject("Part::Box", "Pantalla")
    scr.Length = L["screen_len"]
    scr.Width = P["alto_pantalla"]
    scr.Height = 1.0
    rot = rot_y_for(L["screen_u"])
    base = App.Vector(L["screen_origin"][0], -P["prof_placa"] / 2, L["screen_origin"][1])
    scr.Placement = App.Placement(base, rot)
    tag(scr, "pantalla", "cartulina", "Cartulina blanca con la regla impresa, perpendicular al panel")
    prop(scr, "App::PropertyFloat", "OrtmkResolucion_mm", P["resolucion_regla"])
    prop(scr, "App::PropertyFloat", "OrtmkJuicio_mm", P["juicio_borde_mm"])

    # Montaje: todo va pegado o atornillado a un panel vertical de contrachapado cuya cara delantera
    # (y = −prof_placa/2) lleva impresa la plantilla 1:1 del plano de incidencia.
    y_panel = -P["prof_placa"] / 2
    esp = P["espesor_panel"]
    pan = doc.addObject("Part::Box", "Panel")
    x0, x1, z0, z1 = P["panel_x0"], P["panel_x1"], P["panel_z0"], P["panel_z1"]
    pan.Length, pan.Width, pan.Height = x1 - x0, esp, z1 - z0
    pan.Placement = App.Placement(App.Vector(x0, y_panel - esp, z0), App.Rotation())
    tag(pan, "panel", "madera_MDF", "Panel de contrachapado o DM de %.0f×%.0f mm con la plantilla 1:1 pegada" % (x1 - x0, z1 - z0))

    def taco(nombre, x0, x1, z0, z1, y1, desc):
        t = doc.addObject("Part::Box", nombre)
        t.Length, t.Width, t.Height = x1 - x0, y1 - y_panel, z1 - z0
        t.Placement = App.Placement(App.Vector(x0, y_panel, z0), App.Rotation())
        tag(t, "soporte", "madera_MDF", desc)
        return t

    taco("TacoPrisma", -3, 3, -12, -4, -P["prof_prisma"] / 2,
         "Taco de 6×8 mm: separa el prisma del panel; se pega a la cara triangular trasera (no óptica)")
    rc = L["rod"]
    taco("TacoVarilla", rc[0] - 3, rc[0] + 3, rc[1] - 3, rc[1] + 3, -P["prof_prisma"] / 2,
         "Taco de 6×6 mm donde se pega el extremo trasero de la varilla")
    sl = doc.addObject("Part::Box", "SoporteLaser")
    sl.Length, sl.Width, sl.Height = 30.0, -6.0 - y_panel, 12.0
    u = L["beam"]
    perp = (-u[1], u[0])
    start = (back[0] + u[0] * 2.5 - perp[0] * 6.0, back[1] + u[1] * 2.5 - perp[1] * 6.0)
    sl.Placement = App.Placement(App.Vector(start[0], y_panel, start[1]), rot_y_for(u))
    tag(sl, "soporte", "madera_MDF", "Taco de 30×12 mm, inclinado como el haz: el puntero se apoya delante y se sujeta con dos bridas")

    for name in ("PlacaBruta", "Pozo", "Taladro", "PlacaConPozo"):
        o = doc.getObject(name)
        if App.GuiUp and o.ViewObject:
            o.ViewObject.Visibility = False
    doc.recompute()
    if App.GuiUp:
        for o in doc.Objects:
            if getattr(o, "OrtmkColor", "") and o.ViewObject:
                h = o.OrtmkColor.lstrip("#")
                o.ViewObject.ShapeColor = tuple(int(h[i:i + 2], 16) / 255.0 for i in (0, 2, 4))
                o.ViewObject.Transparency = int(round(100 * (1 - o.OrtmkAlfa)))
    doc.recompute()
    return doc


def main():
    with open(PARAMS, encoding="utf-8") as f:
        P = json.load(f)
    doc = build(P)
    bad = [o.Name for o in doc.Objects if hasattr(o, "Shape") and o.TypeId.startswith("Part::") and (o.Shape.isNull() or not o.Shape.isValid())]
    if bad:
        raise SystemExit("M1: piezas no válidas: %s" % bad)
    # Interferencias entre piezas (volumen común > 1e-3 mm³).
    roles = [o for o in doc.Objects if getattr(o, "OrtmkRol", "")]
    for i, a in enumerate(roles):
        for b in roles[i + 1:]:
            v = a.Shape.common(b.Shape).Volume
            if v > 1e-3:
                raise SystemExit("M1: %s y %s se solapan (%.3f mm³)" % (a.Label, b.Label, v))
    doc.saveAs(OUT)
    if App.GuiUp:
        import ImportGui
        ImportGui.export(roles, os.path.splitext(OUT)[0] + ".step")  # STEP con colores
    else:
        import Import
        Import.export(roles, os.path.splitext(OUT)[0] + ".step")
    App.Console.PrintMessage("M1: CAD guardado en %s (+ .step), %d piezas sin interferencias\n" % (OUT, len(roles)))


main()
if App.GuiUp and os.environ.get("ORTMK_SALIR", "1") == "1":
    os._exit(0)  # modo por lotes (freecad m1_cad.py en una pantalla virtual): cerrar al terminar
