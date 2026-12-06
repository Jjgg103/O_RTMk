# O_RTMk — Modelo M2 (intermedio): construye el CAD paramétrico en FreeCAD.
#
# Autor: Juan José García Gil. Desarrollado con la ayuda de Claude (Anthropic).
#
#   freecadcmd modelos/M2_intermedio/cad/m2_cad.py     (sin colores en el .FCStd: no hay vista)
#   freecad modelos/M2_intermedio/cad/m2_cad.py        (con colores y STEP en color; se cierra solo;
#                                                      ORTMK_SALIR=0 lo deja abierto)
#
# Misma óptica que el M1 (puntero láser, varilla que abre el abanico, prisma N-BK7 y muestra en el
# pocillo de una placa de aluminio), con dos cambios:
#   · la pantalla con regla se sustituye por un sensor de línea TCD1304 (3648 píxeles de 8 µm). Su
#     distancia al prisma se calcula para que el rango de diseño ocupe toda la fila de píxeles;
#   · la placa se mantiene a temperatura constante con un módulo Peltier de 20×20 mm (calienta y
#     enfría) y un disipador con ventilador, gobernados por un PID que lee una NTC calibrada metida
#     en un taladro lateral de la placa.
# La electrónica (microcontrolador, puente H del Peltier, fuente de 12 V) se dibuja como cajas en el
# panel para tener las dimensiones; no interviene en las cuentas.
#
# Coordenadas: X horizontal, Z vertical, plano de incidencia y = 0; la cara de medida del prisma
# está en Z = 0 (el prisma cuelga por debajo, con el vértice hacia abajo).

import json
import math
import os

import FreeCAD as App
import Part  # noqa: F401  (registra los tipos Part::*)

try:
    HERE = os.path.dirname(os.path.abspath(__file__))
except NameError:
    HERE = App.getUserMacroDir(True)
PARAMS = os.environ.get("ORTMK_PARAMETROS", os.path.join(HERE, "parametros_m2.json"))
OUT = os.environ.get("ORTMK_FCSTD", os.path.join(HERE, "M2_intermedio.FCStd"))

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
    """Posiciones ópticas (plano xz). El sensor se coloca a la distancia en la que el rango de diseño
    (más un margen a cada lado) ocupa exactamente la fila de píxeles."""
    a = P["lado_prisma"]
    h = a * math.sqrt(3) / 2
    lam = P["longitud_onda_nm"] * 1e-3
    npr = n_glass(P["material_prisma"], lam)
    A, B, Cc = (-a / 2, 0.0), (0.0, -h), (a / 2, 0.0)
    nL = unit((-math.sqrt(3) / 2, -0.5))
    nR = unit((math.sqrt(3) / 2, -0.5))

    th = math.radians(P["theta_central"])
    back = (-math.sin(th), -math.cos(th))
    E = intersect((0, 0), back, A, B)
    eb = refract(back, (-nL[0], -nL[1]), npr, 1.0)
    rod = (E[0] + eb[0] * P["distancia_varilla"], E[1] + eb[1] * P["distancia_varilla"])
    aperture = (rod[0] + eb[0] * P["distancia_laser"], rod[1] + eb[1] * P["distancia_laser"])
    beam = (-eb[0], -eb[1])

    exits = []
    for n in (P["n_min_diseno"], P["n_max_diseno"]):
        t = math.asin(n / npr)
        d = (math.sin(t), -math.cos(t))
        X = intersect((0, 0), d, Cc, B)
        o = refract(d, (-nR[0], -nR[1]), npr, 1.0)
        exits.append((X, o))
    mid_dir = unit((exits[0][1][0] + exits[1][1][0], exits[0][1][1] + exits[1][1][1]))
    mid_pt = ((exits[0][0][0] + exits[1][0][0]) / 2, (exits[0][0][1] + exits[1][0][1]) / 2)
    L_act = P["sensor_pixeles"] * P["sensor_paso_um"] * 1e-3

    def place(Dp):
        center = (mid_pt[0] + mid_dir[0] * Dp, mid_pt[1] + mid_dir[1] * Dp)
        u = (-mid_dir[1], mid_dir[0])
        hits = []
        for X, o in exits:
            q = intersect(X, o, center, (center[0] + u[0], center[1] + u[1]))
            hits.append((q[0] - center[0]) * u[0] + (q[1] - center[1]) * u[1])
        if hits[1] < hits[0]:
            u = (-u[0], -u[1])
            hits = [-x for x in hits]
        return center, u, hits

    # Bisección en la distancia: (s_max − s_min) + 2·margen = longitud activa.
    lo, hi = 1.0, 400.0
    for _ in range(80):
        mid = 0.5 * (lo + hi)
        _, _, hits = place(mid)
        if hits[1] - hits[0] + 2 * P["margen_sensor"] > L_act:
            hi = mid
        else:
            lo = mid
    Dp = 0.5 * (lo + hi)
    center, u, hits = place(Dp)
    s0 = hits[0] - P["margen_sensor"]
    origin = (center[0] + u[0] * s0, center[1] + u[1] * s0)
    return dict(aperture=aperture, beam=beam, rod=rod, sensor_origin=origin, sensor_u=u, sensor_len=L_act,
                sensor_dist=Dp, mid_dir=mid_dir, n_prism=npr, entry=E)


COLORES = {
    "prisma": ("#7fd3ff", 0.45), "muestra": ("#2f6fff", 0.75), "base": ("#b8bec8", 1.0),
    "termometro": ("#3a3f47", 1.0), "varilla": ("#9ff0d0", 0.55), "laser": ("#c0392b", 1.0),
    "detector": ("#2b2b2b", 1.0), "peltier": ("#eef0f2", 1.0), "disipador": ("#8c96a3", 1.0),
    "electronica": ("#1f7a4a", 1.0), "soporte": ("#c8a06a", 1.0), "panel": ("#e2c79b", 1.0),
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
    return App.Rotation(App.Vector(0, 1, 0), math.degrees(math.atan2(-u[1], u[0])))


def rot_z_to(d):
    return App.Rotation(App.Vector(0, 0, 1), App.Vector(d[0], 0, d[1]))


def box(doc, name, x0, y0, z0, lx, ly, lz):
    b = doc.addObject("Part::Box", name)
    b.Length, b.Width, b.Height = lx, ly, lz
    b.Placement = App.Placement(App.Vector(x0, y0, z0), App.Rotation())
    return b


def build(P):
    doc = App.newDocument("M2_intermedio")
    sheet = doc.addObject("Spreadsheet::Sheet", "Parametros")
    sheet.set("A1", "Parámetro")
    sheet.set("B1", "Valor")
    row = 1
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
    e = P["espesor_placa"]

    # Prisma equilátero, vértice hacia abajo.
    pr = doc.addObject("Part::Wedge", "Prisma")
    for k, x in {
        "Xmin": "-%slado_prisma / 2" % S, "Xmax": "%slado_prisma / 2" % S,
        "Ymin": "0", "Ymax": "%slado_prisma * sqrt(3) / 2" % S,
        "Zmin": "-%sprof_prisma / 2" % S, "Zmax": "%sprof_prisma / 2" % S,
        "X2min": "0", "X2max": "0",
        "Z2min": "-%sprof_prisma / 2" % S, "Z2max": "%sprof_prisma / 2" % S,
    }.items():
        pr.setExpression(k, x)
    pr.Placement = App.Placement(App.Vector(0, 0, 0), App.Rotation(App.Vector(1, 0, 0), -90))
    tag(pr, "prisma", P["material_prisma"], "Prisma equilátero de N-BK7 comprado (25 mm); la cara superior es la cara de medida")

    # Placa con pocillo y taladro lateral para la NTC.
    pb = doc.addObject("Part::Box", "PlacaBruta")
    pb.setExpression("Length", S + "ancho_placa")
    pb.setExpression("Width", S + "prof_placa")
    pb.setExpression("Height", S + "espesor_placa")
    pb.setExpression(".Placement.Base.x", "-%sancho_placa / 2" % S)
    pb.setExpression(".Placement.Base.y", "-%sprof_placa / 2" % S)
    well = doc.addObject("Part::Cylinder", "Pozo")
    well.setExpression("Radius", S + "diametro_pozo / 2")
    well.setExpression("Height", S + "espesor_placa")
    tip_x = P["diametro_pozo"] / 2 + P["pared_sonda"]
    hole = doc.addObject("Part::Cylinder", "Taladro")
    hole.setExpression("Radius", S + "diametro_sonda / 2 + 0.1")
    hole.setExpression("Height", S + "ancho_placa")
    hole.Placement = App.Placement(App.Vector(tip_x, 0, e / 2), App.Rotation(App.Vector(0, 1, 0), 90))
    hole.setExpression(".Placement.Base.x", S + "diametro_pozo / 2 + " + S + "pared_sonda")
    hole.setExpression(".Placement.Base.z", S + "espesor_placa / 2")
    cut1 = doc.addObject("Part::Cut", "PlacaConPozo")
    cut1.Base, cut1.Tool = pb, well
    plate = doc.addObject("Part::Cut", "Placa")
    plate.Base, plate.Tool = cut1, hole
    tag(plate, "base", P["material_placa"],
        "Placa de aluminio de %.0f×%.0f×%.0f mm con el pocillo pasante Ø%.0f, el taladro lateral Ø%.1f de la NTC y la Peltier encima"
        % (P["ancho_placa"], P["prof_placa"], e, P["diametro_pozo"], P["diametro_sonda"] + 0.2))

    smp = doc.addObject("Part::Cylinder", "Muestra")
    smp.setExpression("Radius", S + "diametro_pozo / 2")
    smp.setExpression("Height", S + "altura_muestra")
    tag(smp, "muestra", "muestra", "Líquido a medir: llena el pocillo y moja la cara de medida")

    # NTC calibrada (vaina de acero) en el taladro lateral: su punta es el termómetro del diseño y el
    # sensor del PID.
    probe = doc.addObject("Part::Cylinder", "NTC")
    probe.setExpression("Radius", S + "diametro_sonda / 2")
    probe.setExpression("Height", S + "longitud_sonda")
    probe.Placement = App.Placement(App.Vector(tip_x, 0, e / 2), App.Rotation(App.Vector(0, 1, 0), 90))
    probe.setExpression(".Placement.Base.x", S + "diametro_pozo / 2 + " + S + "pared_sonda")
    probe.setExpression(".Placement.Base.z", S + "espesor_placa / 2")
    tag(probe, "termometro", P["material_sonda"],
        "NTC de 10 kΩ en vaina de acero Ø2 mm con pasta térmica, calibrada a ±0,1 °C contra un termómetro de referencia; la lee el microcontrolador")
    prop(probe, "App::PropertyFloat", "OrtmkExactitud_C", P["termometro_exactitud_C"])
    prop(probe, "App::PropertyFloat", "OrtmkResolucion_C", P["termometro_resolucion_C"])
    prop(probe, "App::PropertyFloat", "OrtmkTau_s", P["termometro_tau_s"])

    # Peltier sobre la placa y disipador con ventilador encima.
    lp, ep, xp = P["lado_peltier"], P["espesor_peltier"], P["x_peltier"]
    pel = box(doc, "Peltier", xp, -lp / 2, e, lp, lp, ep)
    tag(pel, "peltier", "peltier_modulo",
        "Módulo Peltier de %.0f×%.0f×%.1f mm (p. ej. TEC1-03104) con pasta térmica: bombea calor entre la placa y el disipador" % (lp, lp, ep))
    prop(pel, "App::PropertyString", "OrtmkActuador", "peltier")
    prop(pel, "App::PropertyFloat", "OrtmkConsigna_C", P["consigna_C"])
    prop(pel, "App::PropertyFloat", "OrtmkPmax_W", P["peltier_p_max_W"])
    prop(pel, "App::PropertyFloat", "OrtmkPmin_W", P["peltier_p_min_W"])
    prop(pel, "App::PropertyFloat", "OrtmkCOP", P["peltier_cop"])
    prop(pel, "App::PropertyFloat", "OrtmkKp_W_K", P["pid_kp_W_K"])
    prop(pel, "App::PropertyFloat", "OrtmkKi_W_Ks", P["pid_ki_W_Ks"])
    prop(pel, "App::PropertyFloat", "OrtmkKd_Ws_K", P["pid_kd_Ws_K"])
    prop(pel, "App::PropertyFloat", "OrtmkDesfasePrisma_C", P["desfase_prisma_C"])
    ld, hd = P["lado_disipador"], P["alto_disipador"]
    sink = box(doc, "Disipador", xp + lp / 2 - ld / 2, -ld / 2, e + ep, ld, ld, hd)
    tag(sink, "disipador", "aluminio",
        "Disipador de aletas de %.0f×%.0f×%.0f mm con ventilador de 25 mm (5 V): mantiene la cara caliente de la Peltier cerca del ambiente" % (ld, ld, hd))

    # Varilla y láser (como en el M1).
    rod = doc.addObject("Part::Cylinder", "Varilla")
    rod.setExpression("Radius", S + "radio_varilla")
    rod.setExpression("Height", S + "prof_prisma")
    rod.Placement = App.Placement(App.Vector(L["rod"][0], -P["prof_prisma"] / 2, L["rod"][1]), App.Rotation(App.Vector(1, 0, 0), -90))
    tag(rod, "varilla", P["material_varilla"],
        "Trozo de varilla de vidrio Ø4 mm: abre el haz del láser en abanico. Un motor de vibración de móvil pegado a su soporte"
        " la mueve unas micras para que el moteado del láser cambie en cada lectura y se promedie")

    las = doc.addObject("Part::Cylinder", "Laser")
    las.Radius = 6.0
    las.Height = 35.0
    back = (L["aperture"][0] - L["beam"][0] * 35.0, L["aperture"][1] - L["beam"][1] * 35.0)
    las.Placement = App.Placement(App.Vector(back[0], 0, back[1]), rot_z_to(L["beam"]))
    tag(las, "laser", "", "Módulo láser de 650 nm y 1 mW (clase 2) con alimentación de 5 V, encendido por el microcontrolador")
    prop(las, "App::PropertyFloat", "OrtmkLongitudOnda_nm", P["longitud_onda_nm"])
    prop(las, "App::PropertyFloat", "OrtmkToleranciaLongitudOnda_nm", P["tolerancia_longitud_onda_nm"])
    prop(las, "App::PropertyFloat", "OrtmkPotencia_mW", P["potencia_laser_mW"])
    prop(las, "App::PropertyFloat", "OrtmkDiametroHaz_mm", P["diametro_haz"])
    prop(las, "App::PropertyFloat", "OrtmkPolarizacion_deg", P["polarizacion_deg"])
    prop(las, "App::PropertyFloat", "OrtmkDivergencia_mrad", P["divergencia_mrad"])

    # Sensor de línea: el eje X local es la fila de píxeles y el píxel 0 está en el origen de la línea
    # activa. Detrás de la línea (del lado contrario al prisma) van el encapsulado, la PCB y el taco.
    rot = rot_y_for(L["sensor_u"])
    zl = rot.multVec(App.Vector(0, 0, 1))
    md = L["mid_dir"]
    sgn = 1.0 if (zl.x * md[0] + zl.z * md[1]) > 0 else -1.0  # +1: el eje Z local apunta hacia detrás
    o = L["sensor_origin"]
    u = L["sensor_u"]

    def layer(nombre, along0, length, y0, width, depth0, thick):
        """Caja paralela al sensor: de along0 a along0+length en la fila, de depth0 a depth0+thick detrás de la línea."""
        start = App.Vector(o[0] + u[0] * along0, y0, o[1] + u[1] * along0) + zl * (sgn * depth0)
        base = start if sgn > 0 else start - zl * thick
        bx = doc.addObject("Part::Box", nombre)
        bx.Length, bx.Width, bx.Height = length, width, thick
        bx.Placement = App.Placement(base, rot)
        return bx

    th = 1.5
    det = layer("SensorLinea", 0.0, L["sensor_len"], -5.0, 10.0, 0.0, th)
    tag(det, "detector", "",
        "Sensor de línea %s: %d píxeles de %.0f µm (%.1f mm activos), a %.0f mm del prisma; la ventana mira al prisma"
        % (P["sensor_modelo"], P["sensor_pixeles"], P["sensor_paso_um"], L["sensor_len"], L["sensor_dist"]))
    prop(det, "App::PropertyFloat", "OrtmkLineaZ_mm", 0.0 if sgn > 0 else th)  # la línea activa está en base + Z·valor
    prop(det, "App::PropertyFloat", "OrtmkLongitudActiva_mm", L["sensor_len"])
    for k, name, kind in (
        ("sensor_modelo", "OrtmkModelo", "App::PropertyString"), ("sensor_pixeles", "OrtmkPixeles", "App::PropertyInteger"),
        ("sensor_paso_um", "OrtmkPaso_um", "App::PropertyFloat"), ("sensor_pozo_e", "OrtmkPozo_e", "App::PropertyFloat"),
        ("sensor_ruido_lectura_e", "OrtmkRuidoLectura_e", "App::PropertyFloat"),
        ("sensor_oscuridad_e", "OrtmkOscuridad_e", "App::PropertyFloat"), ("sensor_bits_adc", "OrtmkBitsAdc", "App::PropertyInteger"),
        ("sensor_fraccion_pico", "OrtmkFraccionPico", "App::PropertyFloat"),
        ("sensor_moteado_contraste", "OrtmkMoteadoContraste", "App::PropertyFloat"),
        ("sensor_moteado_grano_px", "OrtmkMoteadoGrano_px", "App::PropertyFloat"),
        ("sensor_lecturas", "OrtmkLecturas", "App::PropertyInteger"), ("sensor_desenfoque_px", "OrtmkDesenfoque_px", "App::PropertyFloat"),
        ("sensor_moteado_variable", "OrtmkMoteadoVariable", "App::PropertyBool"),
    ):
        prop(det, kind, name, P[k])
    pcb = layer("PlacaSensor", -11.0, L["sensor_len"] + 22.0, -12.5, 25.0, th + 0.3, 1.6)
    tag(pcb, "electronica", "FR4", "Placa del TCD1304 con su driver (reloj, ICG, SH y amplificador), conectada al microcontrolador")
    y_panel = -P["prof_placa"] / 2
    sd = layer("SoporteSensor", L["sensor_len"] / 2 - 10.0, 20.0, y_panel, -12.5 - y_panel, th + 0.3 + 1.6, 6.0)
    tag(sd, "soporte", "madera_MDF", "Taco de 20×6 mm detrás de la placa del sensor, pegado al panel con el ángulo de la plantilla")

    # Panel de montaje y soportes.
    esp = P["espesor_panel"]
    pts = [L["aperture"], back, o, (o[0] + u[0] * L["sensor_len"], o[1] + u[1] * L["sensor_len"]),
           (-P["ancho_placa"] / 2, 0), (P["ancho_placa"] / 2, e + ep + hd)]
    x0 = math.floor(min(p[0] for p in pts) - 20)
    x1 = math.ceil(max(p[0] for p in pts) + 25)
    z0 = math.floor(min(p[1] for p in pts) - 70)  # deja sitio a la electrónica debajo
    z1 = math.ceil(max(p[1] for p in pts) + 10)
    pan = box(doc, "Panel", x0, y_panel - esp, z0, x1 - x0, esp, z1 - z0)
    tag(pan, "panel", "madera_MDF", "Panel de DM de %.0f×%.0f mm con la plantilla 1:1 pegada" % (x1 - x0, z1 - z0))

    def taco(nombre, xa, xb, za, zb, y1, desc):
        t = box(doc, nombre, xa, y_panel, za, xb - xa, y1 - y_panel, zb - za)
        tag(t, "soporte", "madera_MDF", desc)
        return t

    taco("TacoPrisma", -3, 3, -12, -4, -P["prof_prisma"] / 2,
         "Taco de 6×8 mm: separa el prisma del panel; se pega a la cara triangular trasera (no óptica)")
    rc = L["rod"]
    taco("TacoVarilla", rc[0] - 3, rc[0] + 3, rc[1] - 3, rc[1] + 3, -P["prof_prisma"] / 2,
         "Taco de 6×6 mm donde se pega el extremo trasero de la varilla")
    sl = doc.addObject("Part::Box", "SoporteLaser")
    sl.Length, sl.Width, sl.Height = 30.0, -6.0 - y_panel, 12.0
    bu = L["beam"]
    perp = (-bu[1], bu[0])
    start = (back[0] + bu[0] * 2.5 - perp[0] * 6.0, back[1] + bu[1] * 2.5 - perp[1] * 6.0)
    sl.Placement = App.Placement(App.Vector(start[0], y_panel, start[1]), rot_y_for(bu))
    tag(sl, "soporte", "madera_MDF", "Taco de 30×12 mm inclinado como el haz: el módulo láser se apoya delante y se sujeta con dos bridas")

    # Electrónica bajo el prisma, en el panel (cajas con el tamaño real de los módulos).
    yb = y_panel
    ez = z0 + 8
    esp32 = box(doc, "Microcontrolador", x0 + 10, yb, ez, 52.0, 6.0, 28.0)
    tag(esp32, "electronica", "FR4", "Placa ESP32 (o STM32 «Blue Pill»): lee el sensor y la NTC, ejecuta el PID y envía el perfil por USB/Wi-Fi")
    hb = box(doc, "PuenteH", x0 + 70, yb, ez, 40.0, 12.0, 30.0)
    tag(hb, "electronica", "FR4", "Puente H para la Peltier (p. ej. módulo DRV8871/BTS7960, PWM a 20 kHz con filtro LC): invierte la corriente para enfriar")
    psu = box(doc, "Fuente12V", x0 + 118, yb, ez, 60.0, 30.0, 35.0)
    tag(psu, "electronica", "", "Fuente de 12 V y 3 A (adaptador de enchufe) con regulador de 5 V para láser, sensor y ventilador")

    for name in ("PlacaBruta", "Pozo", "Taladro", "PlacaConPozo"):
        ob = doc.getObject(name)
        if App.GuiUp and ob.ViewObject:
            ob.ViewObject.Visibility = False
    doc.recompute()
    if App.GuiUp:
        for ob in doc.Objects:
            if getattr(ob, "OrtmkColor", "") and ob.ViewObject:
                hx = ob.OrtmkColor.lstrip("#")
                ob.ViewObject.ShapeColor = tuple(int(hx[i:i + 2], 16) / 255.0 for i in (0, 2, 4))
                ob.ViewObject.Transparency = int(round(100 * (1 - ob.OrtmkAlfa)))
    doc.recompute()
    App.Console.PrintMessage("M2: sensor a %.1f mm del prisma, %.2f mm activos\n" % (L["sensor_dist"], L["sensor_len"]))
    return doc


def main():
    with open(PARAMS, encoding="utf-8") as f:
        P = json.load(f)
    doc = build(P)
    bad = [ob.Name for ob in doc.Objects if hasattr(ob, "Shape") and ob.TypeId.startswith("Part::") and (ob.Shape.isNull() or not ob.Shape.isValid())]
    if bad:
        raise SystemExit("M2: piezas no válidas: %s" % bad)
    roles = [ob for ob in doc.Objects if getattr(ob, "OrtmkRol", "")]
    for i, a in enumerate(roles):
        for b in roles[i + 1:]:
            v = a.Shape.common(b.Shape).Volume
            if v > 1e-3:
                raise SystemExit("M2: %s y %s se solapan (%.3f mm³)" % (a.Label, b.Label, v))
    doc.saveAs(OUT)
    if App.GuiUp:
        import ImportGui
        ImportGui.export(roles, os.path.splitext(OUT)[0] + ".step")
    else:
        import Import
        Import.export(roles, os.path.splitext(OUT)[0] + ".step")
    App.Console.PrintMessage("M2: CAD guardado en %s (+ .step), %d piezas sin interferencias\n" % (OUT, len(roles)))


main()
if App.GuiUp and os.environ.get("ORTMK_SALIR", "1") == "1":
    os._exit(0)
