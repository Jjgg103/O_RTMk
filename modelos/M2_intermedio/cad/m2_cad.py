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
# La electrónica (ESP32, placa del sensor, puente H, regulador, placa de conexiones, entrada de 12 V)
# se dibuja con sus piezas reconocibles (PCB, chips, conectores, bornas) y los cables tendidos entre
# los pines según ../electronica.json; no interviene en las cuentas. Cada placa es un «grupo» de
# piezas (propiedad OrtmkGrupo) y cada cable se llama Cable_NN, con NN el número de la conexión.
#
# Versión sin Peltier (modelos/M2_sin_peltier, parámetro «con_peltier»: false): sin Peltier, disipador,
# ventilador, puente H, entrada de 12 V, regulador ni deflector; todo se alimenta por el USB del ESP32.
# Ese modelo llama a este script desde su carpeta (cad/m2sp_cad.py), así que ../electronica.json es el suyo.
#
# Coordenadas: X horizontal, Z vertical, plano de incidencia y = 0; la cara de medida del prisma
# está en Z = 0 (el prisma cuelga por debajo, con el vértice hacia abajo).

import json
import math
import os

import FreeCAD as App
import Part

try:
    HERE = os.path.dirname(os.path.abspath(__file__))
except NameError:
    HERE = App.getUserMacroDir(True)
PARAMS = os.environ.get("ORTMK_PARAMETROS", os.path.join(HERE, "parametros_m2.json"))
ELECTRONICA = os.environ.get("ORTMK_ELECTRONICA", os.path.join(HERE, "..", "electronica.json"))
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
    "mejilla": ("#c3c9d2", 1.0), "cable": ("#d62728", 1.0),
}


def prop(obj, kind, name, value, doc="O_RTMk"):
    obj.addProperty(kind, name, "O_RTMk", doc)
    setattr(obj, name, value)


def tag(obj, rol, material="", descripcion="", grupo="", color=None):
    """grupo: componente al que pertenece la pieza (varias piezas forman una placa); por defecto, la propia pieza."""
    prop(obj, "App::PropertyString", "OrtmkRol", rol, "papel de la pieza para el motor")
    prop(obj, "App::PropertyString", "OrtmkMaterial", material, "material (catálogo del motor)")
    prop(obj, "App::PropertyString", "OrtmkGrupo", grupo or obj.Label, "componente al que pertenece")
    c0, alfa = COLORES.get(rol, ("#cccccc", 1.0))
    color = color or c0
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


# ---------------------------------------------------------------------------------------------------
# Electrónica: placas con sus piezas y cables entre pines (ver ../electronica.json).
# El panel es el plano XZ en y = yp; las placas van paralelas a él sobre separadores y los cables
# corren por encima de las placas en la franja de electrónica y pegados al panel en la zona óptica.

C_PCB_NEGRA, C_PCB_AZUL, C_PCB_MORADA, C_BAQUELITA = "#1b1f24", "#2a6db5", "#5b2c83", "#c9a46a"
C_METAL, C_NEGRO, C_BORNA, C_LATON = "#c9ccd1", "#141414", "#2f7fd0", "#b08d57"


def solido(doc, nombre, shape, grupo, desc, color, rol="electronica", material="FR4", alfa=1.0):
    ob = doc.addObject("Part::Feature", nombre)
    ob.Shape = shape
    tag(ob, rol, material, desc, grupo=grupo, color=color)
    ob.OrtmkAlfa = alfa
    return ob


def caja(x, y, z, lx, ly, lz):
    return Part.makeBox(lx, ly, lz, App.Vector(x, y, z))


def cilindro(r, h, base, eje):
    return Part.makeCylinder(r, h, App.Vector(*base), App.Vector(*eje))


def tubo(pts, r):
    """Cable: un cilindro por tramo (sin esferas en los codos, que a esta escala no se ven y multiplican la malla)."""
    piezas = []
    for a, b in zip(pts, pts[1:]):
        va, vb = App.Vector(*a), App.Vector(*b)
        dv = vb - va
        if dv.Length < 1e-6:
            continue
        piezas.append(Part.makeCylinder(r, dv.Length, va, dv))
    return Part.makeCompound(piezas)


class Placa:
    """PCB paralela al panel: esquina inferior izquierda (x0, z0), tamaño w × h, a «s» mm del panel sobre
    cuatro separadores de latón. Las piezas se ponen encima con coordenadas de la placa."""

    def __init__(self, doc, yp, grupo, nombre, x0, z0, w, h, s, color, desc, grosor=1.6, separadores=True):
        self.doc, self.grupo, self.x0, self.z0, self.w, self.h = doc, grupo, x0, z0, w, h
        self.y0 = yp + s
        self.top = self.y0 + grosor
        solido(doc, grupo + "_PCB", caja(x0, self.y0, z0, w, grosor, h), grupo, desc, color)
        if separadores:
            seps = [cilindro(1.6, s, (x0 + dx, yp, z0 + dz), (0, 1, 0))
                    for dx in (2.5, w - 2.5) for dz in (2.5, h - 2.5)]
            solido(doc, grupo + "_Separadores", seps[0].multiFuse(seps[1:]), grupo,
                   "Separadores de latón M3 de %.0f mm: separan la placa del panel" % s, C_LATON, material="")

    def pieza(self, nombre, u, v, lu, lv, alto, color, desc, base=None, forma=None):
        y = self.top if base is None else base
        sh = forma if forma is not None else caja(self.x0 + u, y, self.z0 + v, lu, alto, lv)
        return solido(self.doc, self.grupo + "_" + nombre, sh, self.grupo, desc, color)

    def p(self, u, v, alto=0.0):
        """Punto sobre la placa (para los cables)."""
        return (self.x0 + u, self.top + alto, self.z0 + v)


def entrada_y_regulador(doc, yp, x0, z0, xj, zj, A, d):
    """Entrada de 12 V y regulador de 5 V (solo con Peltier: sin ella, todo va a 5 V por el USB)."""
    jack = caja(xj, yp, zj, 9, 11, 14).cut(cilindro(3.0, 9, (xj + 4.5, yp + 5.5, zj), (0, 0, 1)))
    solido(doc, "Entrada12V_Conector", jack, "Entrada12V", d("Entrada", "conector hembra de 5,5 × 2,1 mm atornillado al panel"),
           C_NEGRO, material="")
    solido(doc, "Entrada12V_CableAdaptador", cilindro(1.8, 18, (xj + 4.5, yp + 5.5, zj - 18), (0, 0, 1)), "Entrada12V",
           d("Entrada", "cable del adaptador de enchufe (12 V, 2–3 A)"), C_NEGRO, rol="cable", material="")
    A["Entrada"] = (xj + 4.5, yp + 11.6, zj + 10)

    # --- Regulador de 5 V (MP1584, 22 × 17 mm).
    rg = Placa(doc, yp, "Regulador5V", "Regulador5V", x0 + 14, z0 + 17, 22, 17, 4, C_PCB_AZUL,
               d("Regulador", "placa del regulador conmutado (12 V → 5 V)"))
    rg.pieza("Bobina", 7.5, 5, 7, 7, 4.2, "#2a2a2a", d("Regulador", "bobina de 22 µH del convertidor"))
    rg.pieza("Chip", 3, 11, 3, 2, 1.0, C_NEGRO, d("Regulador", "chip MP1584"))
    rg.pieza("Potenciometro", 16, 11, 3.5, 3.5, 3.2, "#3c7dd9", d("Regulador", "potenciómetro: ajustar la salida a 5,0 V antes de conectar nada"))
    A["Regulador.in"] = rg.p(1.5, 8.5, 0.6)
    A["Regulador.out"] = rg.p(20.5, 8.5, 0.6)


def electronica(doc, P, L, G):
    cables_sh = []
    yp, x0, x1, z0 = G["yp"], G["x0"], G["x1"], G["z0"]
    E = json.load(open(ELECTRONICA, encoding="utf-8"))
    comp = {c["id"]: c for c in E["componentes"]}

    def d(cid, texto):
        return comp[cid]["nombre"] + ": " + texto

    A = {}  # anclajes de los cables: (x, y, z)
    peltier = P.get("con_peltier", True)

    # --- Entrada de 12 V: conector DC en el canto inferior izquierdo y el cable del adaptador.
    xj, zj = x0 + 4, z0
    if peltier:
        entrada_y_regulador(doc, yp, x0, z0, xj, zj, A, d)
    # --- Placa de conexiones (baquelita perforada, 36 × 28 mm).
    cx = x0 + 42
    pc = Placa(doc, yp, "PlacaConexiones", "PlacaConexiones", cx, z0 + 7, 36, 28, 5, C_BAQUELITA,
               d("Conexiones", "baquelita perforada con las piezas pequeñas"))
    pc.pieza("Bornas", 3, 20.5, 30, 7.5, 10, C_BORNA, d("Conexiones", "bornas de tornillo: 5V, GND, 3V3, NTC, LASER, MOTOR (de izquierda a derecha)"))
    pc.pieza("Resistencia", 0, 0, 0, 0, 0, "#d8c39a", d("Conexiones", "resistencia de 10 kΩ al 0,1 %: divisor de la NTC"),
             forma=cilindro(1.2, 6.5, (cx + 4, pc.top + 1.2, z0 + 7 + 12), (1, 0, 0)))
    pc.pieza("Q1", 15, 9, 4.5, 3.6, 4.5, C_NEGRO, d("Conexiones", "transistor MOSFET Q1 (2N7000): enciende el láser"))
    pc.pieza("Q2", 22, 9, 4.5, 3.6, 4.5, C_NEGRO, d("Conexiones", "transistor MOSFET Q2 (2N7000): enciende el motor de vibración"))
    pc.pieza("Diodo", 0, 0, 0, 0, 0, "#202020", d("Conexiones", "diodo 1N4148 en paralelo con el motor (protege a Q2)"),
             forma=cilindro(1.0, 4.5, (cx + 29, pc.top + 1.0, z0 + 7 + 6), (1, 0, 0)))
    pc.pieza("Resistencia47", 0, 0, 0, 0, 0, "#d8c39a", d("Conexiones", "resistencia de 47 Ω: baja los 5 V a unos 3 V para el motor"),
             forma=cilindro(1.0, 5.0, (cx + 4, pc.top + 1.0, z0 + 7 + 5), (1, 0, 0)))
    for i, k in enumerate(("5V", "GND", "3V3", "NTC", "LASER", "MOTOR")):
        A["Conexiones." + k] = pc.p(5.5 + 5 * i, 24.25, 10.6)
    if "BME" in comp:
        # Módulo BME280 sobre una tira de 4 pines de 6 mm, por encima de Q1 y lejos del regulador.
        pc.pieza("BME280_Pines", 11.5, 0.5, 10.2, 2.5, 6.0, C_NEGRO, d("BME", "tira de 4 pines (VIN, GND, SCL, SDA) que levanta el módulo sobre la placa"))
        pc.pieza("BME280_Modulo", 10, 0, 13, 10, 1.6, C_PCB_MORADA, d("BME", "módulo de 13 × 10 mm con el sensor de presión, temperatura y humedad"), base=pc.top + 6.0)
        pc.pieza("BME280_Sensor", 15, 4, 2.5, 2.5, 0.9, C_METAL, d("BME", "sensor Bosch BME280 (cápsula metálica de 2,5 mm con el agujero de ventilación)"), base=pc.top + 7.6)
        A["BME"] = pc.p(20.0, 1.75, 7.8)

    # --- ESP32 DevKitC (55 × 28 mm, PCB negra).
    ex = x0 + 84
    es = Placa(doc, yp, "ESP32", "ESP32", ex, z0 + 7, 55, 28, 5, C_PCB_NEGRA,
               d("ESP32", "placa de desarrollo con regulador de 3,3 V, USB y dos filas de 19 pines"))
    es.pieza("Modulo", 29.5, 5, 25.5, 18, 0.8, "#1f2d4a", d("ESP32", "módulo WROOM-32: procesador de doble núcleo a 240 MHz, memoria y antena Wi-Fi"))
    es.pieza("Blindaje", 30, 5.5, 17, 17, 2.4, C_METAL, d("ESP32", "blindaje metálico del procesador"), base=es.top + 0.8)
    es.pieza("USB", -1.5, 10, 6, 8, 3.0, C_METAL, d("ESP32", "conector micro USB: alimentación y comunicación con el ordenador"))
    es.pieza("BotonEN", 0.4, 4.0, 3, 3, 1.5, "#d0d0d0", d("ESP32", "botón EN (reinicio)"))
    es.pieza("BotonBOOT", 0.4, 21.0, 3, 3, 1.5, "#d0d0d0", d("ESP32", "botón BOOT (para cargar el firmware)"))
    es.pieza("PinesArriba", 3.5, 25, 48.3, 2.5, 8.5, C_NEGRO, d("ESP32", "fila superior de pines con conectores Dupont: 5V, GND, 3V3, GPIO25/26/27 (relojes del sensor), GPIO36 (perfil) y GPIO34 (NTC)"))
    es.pieza("PinesAbajo", 3.5, 0.5, 48.3, 2.5, 8.5, C_NEGRO, d("ESP32", "fila inferior de pines: GPIO18/19 (puente H), GPIO23 (láser) y GPIO22 (motor)"))
    for k, uu in (("5V", 5), ("3V3", 8), ("fM", 20), ("OS", 31), ("NTC", 35), ("I2C", 44)):
        A["ESP32." + k] = es.p(uu, 26.25, 9.1)
    for k, uu in (("PWM", 42), ("LASER", 12)):
        A["ESP32." + k] = es.p(uu, 1.75, 9.1)
    A["ESP32.USB"] = (ex - 1.5, es.top + 1.5, z0 + 7 + 14)

    # --- Puente H: módulo DRV8874 y filtro LC sobre baquelita (37 × 26 mm).
    if peltier:
        hx = x0 + 147
        hb = Placa(doc, yp, "PuenteH", "PuenteH", hx, z0 + 7, 37, 26, 5, C_BAQUELITA,
                   d("PuenteH", "baquelita con el módulo DRV8874 y el filtro LC de la salida"))
        yb = hb.top + 2.5
        hb.pieza("Zocalos", 2, 2, 25, 20, 2.5, C_NEGRO, d("PuenteH", "tiras de pines que sujetan el módulo"))
        hb.pieza("Modulo", 2, 2, 25, 20, 1.6, C_PCB_MORADA, d("PuenteH", "módulo DRV8874 (placa de Pololu): dos pares de transistores de 0,2 Ω que invierten la corriente (hasta 2,1 A continuos sin disipador)"), base=yb)
        hb.pieza("Chip", 12, 12, 5, 4, 1.2, C_NEGRO, d("PuenteH", "chip DRV8874"), base=yb + 1.6)
        hb.pieza("BornaPotencia", 3, 2.5, 10, 7.5, 10, C_BORNA, d("PuenteH", "borna de entrada: 12 V (VM) y GND"), base=yb + 1.6)
        hb.pieza("BornaSalida", 15, 2.5, 10, 7.5, 10, C_BORNA, d("PuenteH", "borna de salida OUT1/OUT2 hacia el filtro"), base=yb + 1.6)
        hb.pieza("PinesIN", 6, 19.5, 12.7, 2.5, 8.5, C_NEGRO, d("PuenteH", "pines IN1 e IN2 (PWM del ESP32) y GND"), base=yb + 1.6)
        hb.pieza("Bobina", 0, 0, 0, 0, 0, "#2a2a2a", d("PuenteH", "bobina de 47 µH del filtro LC: alisa el PWM"),
                 forma=cilindro(4.5, 5.5, (hx + 32, hb.top, z0 + 7 + 19), (0, 1, 0)))
        hb.pieza("Condensador", 0, 0, 0, 0, 0, "#1d3f8f", d("PuenteH", "condensador de 470 µF del filtro LC"),
                 forma=cilindro(3.15, 11.0, (hx + 32, hb.top, z0 + 7 + 7), (0, 1, 0)))
        A["PuenteH.VM"] = hb.p(8, 6.25, 2.5 + 1.6 + 10.6)
        A["PuenteH.IN"] = hb.p(12, 20.75, 2.5 + 1.6 + 9.1)
        A["PuenteH.OUT"] = hb.p(32, 19, 6.1)

    # --- Placa del sensor: amplificador y conector en la cara trasera (la que no mira al prisma).
    o, u, zl, sgn, th = G["o"], G["u"], G["zl"], G["sgn"], G["th"]
    Ls = L["sensor_len"]
    rot = rot_y_for(u)

    def capa(nombre, a0, la, y0, wy, p0, grosor, color, desc):
        start = App.Vector(o[0] + u[0] * a0, y0, o[1] + u[1] * a0) + zl * (sgn * p0)
        base = start if sgn > 0 else start - zl * grosor
        sh = Part.makeBox(la, wy, grosor)
        sh.Placement = App.Placement(base, rot)
        return solido(doc, nombre, sh, "PlacaSensor", d("Sensor", desc), color)

    fondo = th + 0.3 + 1.6
    e_lo, e_hi = -11.0, Ls + 11.0
    lo_end = e_lo if (o[1] + u[1] * e_lo) < (o[1] + u[1] * e_hi) else e_hi - 10.0
    capa("PlacaSensor_Conector", lo_end + 2, 8, -7.0, 6.0, fondo, 8.5, C_NEGRO, "conector de 6 pines: 5V, GND, fM, SH, ICG y OS")
    mid = Ls / 2 + (8 if lo_end > 0 else -8)
    capa("PlacaSensor_Amplificador", mid - 3, 6, 2.0, 5.0, fondo, 1.5, C_NEGRO, "amplificador operacional: adapta la salida OS al ADC")
    capa("PlacaSensor_Transistores", mid + 5, 6, 2.0, 5.0, fondo, 1.2, C_NEGRO, "inversores 74HC04: adaptan los relojes de 3,3 V al sensor")
    ac = lo_end + 6
    pa = App.Vector(o[0] + u[0] * ac, 0, o[1] + u[1] * ac) + zl * (sgn * (fondo + 9.1))
    A["Sensor"] = (pa.x, -4.0, pa.z)

    # --- Ventilador sobre el disipador.
    if peltier:
        xs, ld, hv = G["xp"] + G["lp"] / 2 - G["ld"] / 2, G["ld"], P.get("alto_ventilador", 7.0)
        zv = G["e"] + G["ep"] + G["hd"]
        marco = caja(xs, -ld / 2, zv, ld, ld, hv).cut(cilindro(ld / 2 - 1.2, hv, (xs + ld / 2, 0, zv), (0, 0, 1)))
        solido(doc, "Ventilador_Marco", marco, "Ventilador", d("Peltier", "ventilador de %.0f mm a 5 V: siempre encendido; su aire caliente sale hacia arriba, lejos de la óptica" % ld), "#202226", material="")
        solido(doc, "Ventilador_Rotor", cilindro(ld * 0.2, hv - 1, (xs + ld / 2, 0, zv + 0.5), (0, 0, 1)), "Ventilador",
               d("Peltier", "rotor del ventilador"), "#3a3d42", material="")
        A["Ventilador"] = (xs + ld + 0.7, -6.0, zv + hv / 2)

    # --- Motor de vibración, pegado bajo el taco de la varilla.
    rc = G["rod"]
    zm = rc[1] - 3 - 2.0
    solido(doc, "MotorVibracion_Cuerpo", cilindro(2.0, 8.0, (rc[0] - 8, -16.0, zm), (1, 0, 0)), "MotorVibracion",
           d("Vibracion", "motor de 3 V con contrapeso descentrado, pegado con epoxi bajo el taco de la varilla"), C_METAL, material="")
    solido(doc, "MotorVibracion_Contrapeso", cilindro(1.6, 2.0, (rc[0] + 0.3, -16.0, zm), (1, 0, 0)), "MotorVibracion",
           d("Vibracion", "contrapeso descentrado"), C_LATON, material="")
    A["Vibracion"] = (rc[0] - 8.7, -16.0, zm)

    # --- Cables.
    ylo = lambda k: yp + 0.9 + 1.25 * (k % 3)     # pegados al panel (zona óptica)
    yhi = lambda k: yp + 23.0 + 0.9 * k           # por encima de las placas (franja de electrónica)
    zc = lambda k: z0 + 52.0 + 0.95 * k           # canal horizontal entre la electrónica y la óptica
    bk = G["back"]
    bu = L["beam"]
    laser_fin = (bk[0] - bu[0] * 0.7, 0.0, bk[1] - bu[1] * 0.7)

    def franja(a, b, k):
        return [a, (a[0], yhi(k), a[2]), (a[0], yhi(k), zc(k)), (b[0], yhi(k), zc(k)), (b[0], yhi(k), b[2]), b]

    def arriba(a, xr, cola, k):
        """De un pin de la franja a la zona óptica: sube sobre las placas, va al canal, baja al panel,
        corre hasta x = xr y sigue la cola (lista de puntos) hasta el destino."""
        y0 = ylo(k)
        return [a, (a[0], yhi(k), a[2]), (a[0], yhi(k), zc(k)), (a[0], y0, zc(k)), (xr, y0, zc(k))] + \
            [(xr, y0, cola[0][2])] + cola

    def sensor(k, dy):
        sx, sy, sz = A["Sensor"]
        xr = 67.0 + 1.5 * (k % 3)
        return [(xr, ylo(k), sz), (xr, sy + dy, sz), (sx, sy + dy, sz)]

    ntc_cola = [(44.0, ylo(7), G["e"] / 2), (44.0, 0.0, G["e"] / 2), (G["tip_x"] + P["longitud_sonda"] + 0.7, 0.0, G["e"] / 2)]
    if peltier:
        zpel = G["e"] + G["ep"] / 2
        pel_cola = [(46.0, ylo(10), zpel), (46.0, -5.0, zpel), (G["xp"] + G["lp"] + 0.7, -5.0, zpel)]
        ven = A["Ventilador"]
        xven = max(48.0, ven[0] + 1.8)
        ven_cola = [(xven, ylo(11), ven[2]), (xven, ven[1], ven[2]), ven]
    las_cola = [(laser_fin[0], ylo(13), laser_fin[2]), laser_fin]
    mot = A["Vibracion"]
    mot_cola = [(mot[0] - 2.0, ylo(14), mot[2]), (mot[0] - 2.0, mot[1], mot[2]), mot]
    usb = A["ESP32.USB"]

    # Recorrido de cada cable, por el campo «ruta» de la conexión en electronica.json (lambdas: solo se
    # evalúan las de las conexiones que existen, porque sin Peltier faltan sus anclajes).
    rutas = {
        "entrada_regulador": lambda: franja(A["Entrada"], A["Regulador.in"], 0),
        "entrada_puente": lambda: franja(A["Entrada"], A["PuenteH.VM"], 1),
        "regulador_conexiones": lambda: franja(A["Regulador.out"], A["Conexiones.5V"], 2),
        "conexiones_esp32": lambda: franja(A["Conexiones.GND"], A["ESP32.5V"], 3),
        "conexiones_sensor": lambda: arriba(A["Conexiones.3V3"], 67.0 + 1.5 * (4 % 3), sensor(4, 1.4), 4),
        "relojes_sensor": lambda: arriba(A["ESP32.fM"], 67.0 + 1.5 * (5 % 3), sensor(5, 0.0), 5),
        "salida_sensor": lambda: arriba(A["ESP32.OS"], 67.0 + 1.5 * (6 % 3), sensor(6, -1.4), 6),
        "ntc": lambda: arriba(A["Conexiones.NTC"], 44.0, ntc_cola, 7),
        "ntc_esp32": lambda: franja(A["Conexiones.NTC"], A["ESP32.NTC"], 8),
        "pwm_puente": lambda: franja(A["ESP32.PWM"], A["PuenteH.IN"], 9),
        "peltier": lambda: arriba(A["PuenteH.OUT"], 46.0, pel_cola, 10),
        "ventilador": lambda: arriba(A["Conexiones.5V"], xven, ven_cola, 11),
        "esp32_conexiones": lambda: franja(A["ESP32.LASER"], A["Conexiones.LASER"], 12),
        "laser": lambda: arriba(A["Conexiones.LASER"], laser_fin[0], las_cola, 13),
        "motor": lambda: arriba(A["Conexiones.MOTOR"], mot[0] - 2.0, mot_cola, 14),
        "usb": lambda: [usb, (usb[0] - 3.5, usb[1], usb[2]), (usb[0] - 3.5, usb[1], z0 - 16.0)],
        "bme": lambda: franja(A["BME"], A["ESP32.I2C"], 15),
    }
    for i, cx_ in enumerate(E["conexiones"], start=1):
        pts = rutas[cx_["ruta"]]()
        r = 0.9 if cx_["tipo"] in ("potencia", "datos") else 0.6
        de = comp.get(cx_["de"], {}).get("nombre", cx_["de"])
        a_ = comp.get(cx_["a"], {}).get("nombre", "el ordenador" if cx_["a"] == "PC" else cx_["a"])
        cables_sh.append(tubo(pts, r))
        solido(doc, "Cable_%02d" % i, cables_sh[-1], "Cables", "Cable %d — %s: de %s a %s. %s" % (i, cx_["senal"], de, a_, cx_["explicacion"]),
               cx_["color"], rol="cable", material="")

    # --- Deflector: chapa de aluminio horizontal entre la franja de electrónica y la óptica. La electrónica
    # disipa ~1,3 W y su aire caliente sube; el deflector lo desvía hacia delante y a los lados para que no
    # bañe la placa ni el prisma. Los cables lo atraviesan por agujeros a su medida.
    if not peltier:
        return  # sin Peltier la electrónica disipa ~1 W y no hay deflector (no está en los costes)
    placas = ("Regulador5V", "PlacaConexiones", "ESP32", "PuenteH", "Entrada12V")
    zt = max(ob.Shape.BoundBox.ZMax for ob in doc.Objects if getattr(ob, "OrtmkGrupo", "") in placas and ob.OrtmkRol != "cable")
    zo = min(ob.Shape.BoundBox.ZMin for ob in doc.Objects
             if getattr(ob, "OrtmkRol", "") not in ("", "cable", "panel", "electronica") and ob.Shape.BoundBox.ZMin > zt)
    ed = P["espesor_deflector"]
    zd = 0.5 * (zt + zo) - ed / 2
    defl = caja(x0 + 3, yp, zd, x1 - x0 - 6, -0.5 - yp, ed)
    for c in cables_sh:
        defl = defl.cut(c)
    solido(doc, "Deflector", defl, "Deflector",
           "Deflector de chapa de aluminio de %.1f mm sobre la electrónica (z = %.0f mm): desvía el aire que calientan las placas para que no suba hasta la óptica" % (ed, zd),
           "#aeb6bf", rol="deflector", material="aluminio")
    print("deflector: placas hasta z = %.1f, óptica desde z = %.1f, deflector en z = %.1f" % (zt, zo, zd), flush=True)

def build(P):
    doc = App.newDocument(P.get("documento", "M2_intermedio"))
    peltier = P.get("con_peltier", True)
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
        "Placa de aluminio de %.0f×%.0f×%.0f mm con el pocillo pasante Ø%.0f y el taladro lateral Ø%.1f de la NTC%s"
        % (P["ancho_placa"], P["prof_placa"], e, P["diametro_pozo"], P["diametro_sonda"] + 0.2,
           " y la Peltier encima" if peltier else ": sin Peltier, su masa amortigua los cambios de temperatura"))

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
    lp, ep, xp = P.get("lado_peltier", 0.0), P.get("espesor_peltier", 0.0), P.get("x_peltier", 0.0)
    ld, hd = P.get("lado_disipador", 0.0), P.get("alto_disipador", 0.0)
    if peltier:
        pel = box(doc, "Peltier", xp, -lp / 2, e, lp, lp, ep)
        tag(pel, "peltier", "peltier_modulo",
            "Módulo Peltier de %.0f×%.0f×%.1f mm (p. ej. TEC1-03104) con pasta térmica: bombea calor entre la placa y el disipador" % (lp, lp, ep))
        prop(pel, "App::PropertyString", "OrtmkActuador", "peltier")
        prop(pel, "App::PropertyFloat", "OrtmkConsigna_C", P["consigna_C"])
        prop(pel, "App::PropertyFloat", "OrtmkPmax_W", P["peltier_p_max_W"])
        prop(pel, "App::PropertyFloat", "OrtmkPmin_W", P["peltier_p_min_W"])
        prop(pel, "App::PropertyFloat", "OrtmkCOP", P["peltier_cop"])
        for k, nm in (("tec_imax_A", "OrtmkTecImax_A"), ("tec_vmax_V", "OrtmkTecVmax_V"), ("tec_dtmax_K", "OrtmkTecDTmax_K"), ("tec_th_K", "OrtmkTecTh_K"),
                      ("v_limite_V", "OrtmkVLimite_V"), ("r_driver_ohm", "OrtmkRDriver_ohm")):
            prop(pel, "App::PropertyFloat", nm, P[k])
        prop(pel, "App::PropertyFloat", "OrtmkKp_W_K", P["pid_kp_W_K"])
        prop(pel, "App::PropertyFloat", "OrtmkKi_W_Ks", P["pid_ki_W_Ks"])
        prop(pel, "App::PropertyFloat", "OrtmkKd_Ws_K", P["pid_kd_Ws_K"])
        prop(pel, "App::PropertyFloat", "OrtmkDesfasePrisma_C", P["desfase_prisma_C"])
        sink = box(doc, "Disipador", xp + lp / 2 - ld / 2, -ld / 2, e + ep, ld, ld, hd)
        tag(sink, "disipador", "aluminio",
            "Disipador de aletas de %.0f×%.0f×%.0f mm con ventilador (unos %.0f K/W): saca el calor de la cara caliente de la Peltier. Con uno de 25 mm (6 K/W) se calentaba hasta 55 °C y la Peltier no podía con la placa" % (ld, ld, hd, P["rth_disipador_K_W"]))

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
           (-P["ancho_placa"] / 2, 0), (P["ancho_placa"] / 2, e + (ep + hd + P.get("alto_ventilador", 7.0) if peltier else 0.0))]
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

    em = P.get("espesor_mejilla", 3.0)
    taco("TacoPrisma", -3, 3, -12, -4, -P["prof_prisma"] / 2 - em,
         "Taco de 6×8 mm: separa el prisma (con su mejilla trasera) del panel; se pega a la mejilla")

    # Mejillas: chapas de aluminio con la forma de las caras triangulares del prisma (no ópticas), con
    # una pestaña que se atornilla bajo la placa. Hacen que el prisma siga la temperatura de la placa.
    a = P["lado_prisma"]
    hgt = a * math.sqrt(3) / 2
    for nombre, y0, desc in (("MejillaDelantera", P["prof_prisma"] / 2, "delantera"), ("MejillaTrasera", -P["prof_prisma"] / 2 - em, "trasera")):
        tri = Part.makePolygon([App.Vector(-a / 2, y0, 0), App.Vector(a / 2, y0, 0), App.Vector(0, y0, -hgt), App.Vector(-a / 2, y0, 0)])
        wm = P.get("ancho_mejilla", 16.0)  # deja libres los tacos de la varilla y del prisma
        sol = Part.Face(tri).extrude(App.Vector(0, em, 0)).common(Part.makeBox(wm, em, hgt, App.Vector(-wm / 2, y0, -hgt)))
        ya, yb2 = (y0, P["prof_placa"] / 2) if y0 > 0 else (-P["prof_placa"] / 2, y0 + em)
        sol = sol.fuse(Part.makeBox(wm, yb2 - ya, 3.0, App.Vector(-wm / 2, ya, -3.0))).removeSplitter()
        m = doc.addObject("Part::Feature", nombre)
        m.Shape = sol
        tag(m, "mejilla", "aluminio", "Mejilla %s: chapa de aluminio de %.0f mm recortada de la cara triangular del prisma y una pestaña"
            " que se atornilla (2 × M2,5) bajo la placa; pasta térmica contra el prisma" % (desc, em), grupo="Mejillas")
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

    electronica(doc, P, L, dict(yp=y_panel, x0=x0, x1=x1, z0=z0, back=back, o=o, u=u, zl=zl, sgn=sgn, th=th,
                                tip_x=tip_x, e=e, ep=ep, hd=hd, xp=xp, lp=lp, ld=ld, rod=L["rod"]))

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
    App.Console.PrintMessage(("M2" if peltier else "M2 sin Peltier") + ": sensor a %.1f mm del prisma, %.2f mm activos\n" % (L["sensor_dist"], L["sensor_len"]))
    return doc


def fallo(msg):
    App.Console.PrintError(msg + "\n")
    print(msg, flush=True)
    raise SystemExit(msg)


def main():
    with open(PARAMS, encoding="utf-8") as f:
        P = json.load(f)
    doc = build(P)
    bad = [ob.Name for ob in doc.Objects if hasattr(ob, "Shape") and ob.TypeId.startswith("Part::") and (ob.Shape.isNull() or not ob.Shape.isValid())]
    if bad:
        fallo("M2: piezas no válidas: %s" % bad)
    roles = [ob for ob in doc.Objects if getattr(ob, "OrtmkRol", "")]
    libres = {"cable", "electronica"}
    for i, a in enumerate(roles):
        for b in roles[i + 1:]:
            if a.OrtmkRol == "cable" and b.OrtmkRol in libres or b.OrtmkRol == "cable" and a.OrtmkRol in libres:
                continue
            if not a.Shape.BoundBox.intersect(b.Shape.BoundBox):
                continue
            v = a.Shape.common(b.Shape).Volume
            if v > 1e-3:
                fallo("M2: %s y %s se solapan (%.3f mm³)" % (a.Label, b.Label, v))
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
