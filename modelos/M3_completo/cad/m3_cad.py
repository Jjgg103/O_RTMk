# O_RTMk — Modelo M3 (completo, diseño de referencia): construye el CAD en FreeCAD.
#
# Autor: Juan José García Gil. Desarrollado con la ayuda de Claude (Anthropic).
#
#   engine/cmake-build-release/ortmk geometria --salida modelos/M3_completo/cad/geometria_m3.json
#   freecadcmd modelos/M3_completo/cad/m3_cad.py      (sin colores en el .FCStd)
#   freecad modelos/M3_completo/cad/m3_cad.py         (con colores; se cierra solo; ORTMK_SALIR=0 lo deja abierto)
#
# La óptica sale del motor (geometria_m3.json): prisma de N-SF11 en trapecio, LED ámbar con difusor y
# filtro interferencial de 589,3 nm en un tubo, lente de f ≈ 64 mm en otro tubo y sensor TCD1304 en
# su plano focal. Alrededor: la montura termostatada (bloque de aluminio con el pocillo, la tapa,
# mejillas en las caras del prisma, Pt100 y Peltier con disipador y ventilador), un bastidor de
# aluminio que sujeta todo con tacos, y la electrónica (STM32, MAX31865, puente H, driver del LED,
# regulador) con los cables de ../electronica.json.
#
# Coordenadas: el plano de incidencia del motor (x, y) es el plano XZ (X = x, Z = y); la cara de
# medida está en Z = 0 y el prisma cuelga por debajo; el espesor del prisma va en Y.

import json
import math
import os
import sys

import FreeCAD as App
import Part

try:
    HERE = os.path.dirname(os.path.abspath(__file__))
except NameError:
    HERE = App.getUserMacroDir(True)
sys.path.insert(0, os.path.join(HERE, "..", "..", "comun"))
from cad_comun import (C_ALU, C_ANODIZADO, C_BAQUELITA, C_BORNA, C_LATON, C_METAL, C_NEGRO, C_PCB_AZUL,  # noqa: E402
                       C_PCB_MORADA, C_PCB_VERDE, Placa, caja, caja_orientada, cilindro, colorear, comprobar, guardar,
                       prop, solido, tubo)

GEOM = os.environ.get("ORTMK_GEOMETRIA", os.path.join(HERE, "geometria_m3.json"))
PARAMS = os.environ.get("ORTMK_PARAMETROS", os.path.join(HERE, "parametros_m3.json"))
ELECTRONICA = os.path.join(HERE, "..", "electronica.json")
OUT = os.environ.get("ORTMK_FCSTD", os.path.join(HERE, "M3_completo.FCStd"))


def build(G, P):
    doc = App.newDocument("M3_completo")
    sheet = doc.addObject("Spreadsheet::Sheet", "Parametros")
    sheet.set("A1", "Parámetro")
    sheet.set("B1", "Valor")
    r = 1
    for k, v in P.items():
        if k.startswith("_"):
            continue
        r += 1
        sheet.set("A%d" % r, k)
        sheet.set("B%d" % r, ("'" + v) if isinstance(v, str) else str(v))
    E = json.load(open(ELECTRONICA, encoding="utf-8"))
    comp = {c["id"]: c for c in E["componentes"]}

    def d(cid, texto):
        return comp[cid]["nombre"] + ": " + texto

    pr = G["prisma"]
    prof = pr["profundidad_mm"]
    # --- Prisma (trapecio del motor) extruido en Y.
    poly = [App.Vector(x, -prof / 2, z) for x, z in pr["poligono"]]
    prisma = Part.Face(Part.makePolygon(poly + [poly[0]])).extrude(App.Vector(0, prof, 0))
    ob = solido(doc, "Prisma", prisma, "Prisma",
                "Prisma de %s a medida: trapecio con β = %.1f°, cara de medida de %.0f mm, %.0f mm de alto y %.0f mm de largo, pulido λ/4"
                % (pr["vidrio"], pr["beta_deg"], pr["poligono"][1][0] - pr["poligono"][0][0], -pr["poligono"][2][1], prof),
                "#7fd3ff", rol="prisma", material=pr["vidrio"], alfa=0.45)

    # --- Montura: bloque de aluminio con el pocillo pasante y el taladro de la Pt100.
    mx0, mx1, my, mz = P["montura_x0"], P["montura_x1"], P["montura_prof"] / 2, P["montura_alto"]
    rp = P["diametro_pozo"] / 2
    mont = caja(mx0, -my, 0, mx1 - mx0, 2 * my, mz).cut(cilindro(rp, mz, (0, 0, 0), (0, 0, 1)))
    tip = -rp - P["pared_pt100"]
    mont = mont.cut(cilindro(1.6, tip - mx0, (mx0, 0, mz / 2), (1, 0, 0)))
    solido(doc, "Montura", mont, "Montura",
           "Montura de aluminio mecanizada (%.0f × %.0f × %.0f mm): pocillo pasante Ø%.0f sobre la cara de medida, taladro de la Pt100 y la Peltier encima"
           % (mx1 - mx0, 2 * my, mz, 2 * rp), C_ALU, rol="base", material="aluminio")
    solido(doc, "Muestra", cilindro(rp, 3.0, (0, 0, 0), (0, 0, 1)), "Muestra", "Líquido a medir: llena el fondo del pocillo",
           "#2f6fff", rol="muestra", material="muestra", alfa=0.75)
    tapa = cilindro(rp + 3, 2.5, (0, 0, mz), (0, 0, 1)).fuse(cilindro(2.5, 4.0, (0, 0, mz + 2.5), (0, 0, 1)))
    solido(doc, "Tapa", tapa, "Tapa", "Tapa de aluminio del pocillo: evita la evaporación y que la muestra se enfríe por arriba",
           C_ALU, rol="tapa", material="aluminio")
    lpt = P["largo_pt100"]
    pt = solido(doc, "Pt100", cilindro(1.4, lpt, (tip - lpt, 0, mz / 2), (1, 0, 0)), "Pt100",
                d("Pt100", "elemento de lámina en vaina cerámica Ø2,8 mm con pasta térmica; la punta queda a %.0f mm del pocillo" % P["pared_pt100"]),
                "#e8e8e8", rol="termometro", material="acero_inox")
    prop(pt, "App::PropertyFloat", "OrtmkExactitud_C", P["pt100_exactitud_C"])
    prop(pt, "App::PropertyFloat", "OrtmkResolucion_C", 0.01)
    prop(pt, "App::PropertyFloat", "OrtmkTau_s", 3.0)
    prop(pt, "App::PropertyVector", "OrtmkPunta", App.Vector(tip, 0, mz / 2))

    # Mejillas en las caras trapezoidales (no ópticas) del prisma, con pestaña bajo la montura.
    em = P["espesor_mejilla"]
    xw = pr["poligono"][1][0] - pr["poligono"][0][0]
    for nombre, y0 in (("MejillaDelantera", prof / 2), ("MejillaTrasera", -prof / 2 - em)):
        pts = [App.Vector(x, y0, z) for x, z in pr["poligono"]]
        m = Part.Face(Part.makePolygon(pts + [pts[0]])).extrude(App.Vector(0, em, 0))
        ya, yb = (y0, my) if y0 > 0 else (-my, y0 + em)
        m = m.fuse(caja(-xw / 2, ya, -3.0, xw, yb - ya, 3.0)).removeSplitter()
        solido(doc, nombre, m, "Mejillas", "Mejilla de aluminio de %.0f mm en la cara trapezoidal del prisma, atornillada bajo la montura: el prisma sigue su temperatura" % em,
               C_ALU, rol="mejilla", material="aluminio")

    # Peltier, disipador y ventilador.
    xp, lp, ep = P["x_peltier"], P["lado_peltier"], P["espesor_peltier"]
    pel = solido(doc, "Peltier", caja(xp, -lp / 2, mz, lp, lp, ep), "Peltier",
                 d("Peltier", "módulo Peltier de %.0f × %.0f mm y 71 pares (p. ej. TEC1-07105: %.0f A, %.1f V) con pasta térmica en las dos caras"
                   % (lp, lp, P["tec_imax_A"], P["tec_vmax_V"])), "#eef0f2", rol="peltier", material="peltier_modulo")
    prop(pel, "App::PropertyString", "OrtmkActuador", "peltier")
    for k, nm in (("consigna_C", "OrtmkConsigna_C"), ("peltier_p_max_W", "OrtmkPmax_W"), ("peltier_p_min_W", "OrtmkPmin_W"),
                  ("pid_kp_W_K", "OrtmkKp_W_K"), ("pid_ki_W_Ks", "OrtmkKi_W_Ks"), ("pid_kd_Ws_K", "OrtmkKd_Ws_K"),
                  ("desfase_prisma_C", "OrtmkDesfasePrisma_C"), ("tec_imax_A", "OrtmkTecImax_A"), ("tec_vmax_V", "OrtmkTecVmax_V"),
                  ("tec_dtmax_K", "OrtmkTecDTmax_K"), ("tec_th_K", "OrtmkTecTh_K"), ("v_limite_V", "OrtmkVLimite_V"), ("r_driver_ohm", "OrtmkRDriver_ohm")):
        prop(pel, "App::PropertyFloat", nm, P[k])
    prop(pel, "App::PropertyFloat", "OrtmkCOP", 0.6)
    ld, hd = P["lado_disipador"], P["alto_disipador"]
    xs = xp + lp / 2 - ld / 2
    solido(doc, "Disipador", caja(xs, -ld / 2, mz + ep, ld, ld, hd), "Disipador", d("Peltier", "disipador de aletas de %.0f × %.0f × %.0f mm con ventilador (unos %.0f K/W)" % (ld, ld, hd, P["rth_disipador_K_W"])),
           "#8c96a3", rol="disipador", material="aluminio")
    hv = P["alto_ventilador"]
    zv = mz + ep + hd
    marco = caja(xs, -ld / 2, zv, ld, ld, hv).cut(cilindro(ld / 2 - 1.5, hv, (xs + ld / 2, 0, zv), (0, 0, 1)))
    solido(doc, "Ventilador_Marco", marco, "Ventilador", d("Peltier", "ventilador de %.0f mm a 12 V" % ld), "#202226", material="")
    solido(doc, "Ventilador_Rotor", cilindro(7.0, hv - 1, (xs + ld / 2, 0, zv + 0.5), (0, 0, 1)), "Ventilador", d("Peltier", "rotor del ventilador"),
           "#3a3d42", material="")

    # --- Fuente: tubo negro con el LED, el difusor y el filtro, sobre el eje de entrada.
    led = G["led"]
    e = led["eje"]                                   # del prisma hacia el LED
    dist = G["instrumento"]["fuente"]["distancia_mm"]
    Ent = (led["posicion"][0] - e[0] * dist, led["posicion"][1] - e[1] * dist)   # punto de entrada en el prisma

    def eje_e(s):
        return (Ent[0] + e[0] * s, 0.0, Ent[1] + e[1] * s)

    ev = (e[0], 0, e[1])
    s0, s1 = 4.0, dist + 8.0
    tubo_f = cilindro(8.0, s1 - s0, eje_e(s0), ev).cut(cilindro(6.6, s1 - s0 - 2, eje_e(s0), ev))
    solido(doc, "TuboFuente_Tubo", tubo_f, "TuboFuente", d("LED", "tubo de aluminio anodizado negro Ø16 mm: aloja la fuente y no deja pasar luz parásita"),
           C_ANODIZADO, rol="optica", material="aluminio", alfa=0.35)
    solido(doc, "TuboFuente_Filtro", cilindro(6.25, 3.0, eje_e(9.0), ev), "TuboFuente",
           d("LED", "filtro interferencial de 589,3 nm y 10 nm de ancho, Ø12,5 mm: deja pasar solo la luz de la línea D del sodio"),
           "#d9c27a", rol="optica", material="", alfa=0.7)
    solido(doc, "TuboFuente_Difusor", cilindro(6.25, 1.5, eje_e(17.0), ev), "TuboFuente",
           d("LED", "difusor de vidrio opal: reparte la luz del LED en todos los ángulos"), "#f2f2f2", rol="optica", material="", alfa=0.8)
    solido(doc, "TuboFuente_LED", cilindro(2.5, 6.0, eje_e(dist - 3.0), ev).fuse(cilindro(2.9, 1.0, eje_e(dist + 3.0), ev)), "TuboFuente",
           d("LED", "LED ámbar de 590 nm y 5 mm"), "#f0a020", rol="optica", material="")
    led_fin = eje_e(s1 + 0.9)

    # --- Lente y tubo hasta el sensor.
    le = G["lente"]
    a = le["eje"]
    Lc = le["centro"]
    fl = le["focal_mm"]

    def eje_a(s):
        return (Lc[0] + a[0] * s, 0.0, Lc[1] + a[1] * s)

    av = (a[0], 0, a[1])
    solido(doc, "TuboLente_Lente", cilindro(6.35, 3.2, eje_a(-1.6), av), "TuboLente",
           "Lente acromática de f = %.1f mm y Ø12,7 mm: lleva cada ángulo de salida del prisma a un píxel del sensor" % fl,
           "#bfe8ff", rol="optica", material="", alfa=0.55)
    tl = cilindro(10.0, fl - 2 - (-5), eje_a(-5.0), av).cut(cilindro(8.4, fl - 2 - (-5), eje_a(-5.0), av))
    tl = tl.cut(cilindro(6.35, 3.2, eje_a(-1.6), av))
    solido(doc, "TuboLente_Tubo", tl, "TuboLente", "Tubo de aluminio anodizado negro Ø20 mm entre la lente y el sensor: oscuridad para el sensor",
           C_ANODIZADO, rol="optica", material="aluminio", alfa=0.3)

    # --- Sensor en el plano focal y su placa (detrás, en −n).
    se = G["sensor"]
    S = se["centro"]
    u = se["direccion_pixeles"]
    La = se["longitud_activa_mm"]
    solido(doc, "Sensor", caja_orientada(S, u, -20.8, 41.6, -5.0, 10.0, -3.0, 3.0), "Sensor",
           d("Sensor", "TCD1304 (%.1f mm activos) en el plano focal de la lente" % La), "#2b2b2b", rol="sensor", material="")
    solido(doc, "PlacaSensor_PCB", caja_orientada(S, u, -30.0, 60.0, -15.0, 30.0, -4.6, 1.6), "PlacaSensor",
           d("Sensor", "placa del sensor con el amplificador de la salida OS"), C_PCB_VERDE)
    solido(doc, "PlacaSensor_Conector", caja_orientada(S, u, -28.0, 8.0, -6.0, 6.0, -13.1, 8.5), "PlacaSensor",
           d("Sensor", "conector de 6 pines: 5V, GND, fM, SH, ICG y OS"), C_NEGRO)
    solido(doc, "PlacaSensor_Amplificador", caja_orientada(S, u, 5.0, 6.0, 3.0, 5.0, -6.1, 1.5), "PlacaSensor",
           d("Sensor", "amplificador operacional"), C_NEGRO)
    ca = caja_orientada(S, u, -24.0, 0.001, -3.0, 0.001, -13.6, 0.001).BoundBox.Center

    # --- Bastidor y tacos.
    yb = P["y_bastidor"]
    bx0, bx1, bz0, bz1 = P["bastidor_x0"], P["bastidor_x1"], P["bastidor_z0"], P["bastidor_z1"]
    solido(doc, "Bastidor", caja(bx0, yb - 4, bz0, bx1 - bx0, 4, bz1 - bz0), "Bastidor",
           "Bastidor de aluminio de 4 mm (%.0f × %.0f mm): sujeta la montura, los tubos, el sensor y la electrónica" % (bx1 - bx0, bz1 - bz0),
           C_ANODIZADO, rol="panel", material="aluminio")
    solido(doc, "SoporteMontura", caja(mx0, yb, 0, mx1 - mx0, -my - yb, mz), "Soportes", "Taco de aluminio entre la montura y el bastidor",
           C_ALU, rol="soporte", material="aluminio")
    solido(doc, "SoporteFuente", caja_orientada(Ent, e, 14.0, 10.0, yb, -8.0 - yb, -5.0, 10.0), "Soportes", "Abrazadera del tubo de la fuente",
           C_ALU, rol="soporte", material="aluminio")
    solido(doc, "SoporteLente", caja_orientada(Lc, a, 25.0, 10.0, yb, -10.0 - yb, -6.0, 12.0), "Soportes", "Abrazadera del tubo de la lente",
           C_ALU, rol="soporte", material="aluminio")
    solido(doc, "SoporteSensor", caja_orientada(S, u, -10.0, 20.0, yb, -15.0 - yb, -9.6, 5.0), "Soportes", "Taco detrás de la placa del sensor",
           C_ALU, rol="soporte", material="aluminio")

    # --- Electrónica (en el bastidor, piezas hacia +y).
    A = {}
    xj, zj = bx0 + 2, bz0
    jack = caja(xj, yb, zj, 9, 11, 14).cut(cilindro(3.0, 9, (xj + 4.5, yb + 5.5, zj), (0, 0, 1)))
    solido(doc, "Entrada12V_Conector", jack, "Entrada12V", d("Entrada", "conector DC de 5,5 × 2,1 mm"), C_NEGRO, material="")
    solido(doc, "Entrada12V_CableAdaptador", cilindro(1.8, 16, (xj + 4.5, yb + 5.5, zj - 16), (0, 0, 1)), "Entrada12V",
           d("Entrada", "cable del adaptador de 12 V y 3 A"), C_NEGRO, rol="cable", material="")
    A["Entrada"] = (xj + 4.5, yb + 11.6, zj + 10)

    rg = Placa(doc, yb, "Regulador5V", bx0 + 14, bz0 + 18, 22, 17, 4, C_PCB_AZUL, d("Regulador", "regulador conmutado 12 V → 5 V"))
    rg.pieza("Bobina", 7.5, 5, 7, 7, 4.2, "#2a2a2a", d("Regulador", "bobina del convertidor"))
    rg.pieza("Potenciometro", 16, 11, 3.5, 3.5, 3.2, "#3c7dd9", d("Regulador", "potenciómetro: ajustar a 5,0 V"))
    A["Regulador.in"], A["Regulador.out"] = rg.p(1.5, 8.5, 0.6), rg.p(20.5, 8.5, 0.6)

    dx = bx0 + 40
    dr = Placa(doc, yb, "DriverLED", dx, bz0 + 12, 28, 24, 5, C_BAQUELITA, d("Driver", "baquelita con el driver del LED"))
    dr.pieza("Bornas", 1.5, 16.5, 25, 7.5, 10, C_BORNA, d("Driver", "bornas: 5V, GND, LED+, LED−, EN"))
    dr.pieza("Transistor", 6, 6, 4.5, 3.6, 4.5, C_NEGRO, d("Driver", "transistor de la fuente de corriente"))
    dr.pieza("Resistencia", 0, 0, 0, 0, 0, "#d8c39a", d("Driver", "resistencia que fija los 20 mA"),
             forma=cilindro(1.1, 6.0, (dx + 14, dr.top + 1.1, bz0 + 12 + 8), (1, 0, 0)))
    for i, k in enumerate(("5V", "GND", "LEDp", "LEDn", "EN")):
        A["Driver." + k] = dr.p(4 + 5 * i, 20.25, 10.6)
    if "BME" in comp:
        # Módulo BME280 sobre una tira de 4 pines de 6 mm, encima de la resistencia del driver.
        dr.pieza("BME280_Pines", 14.5, 1.5, 10.2, 2.5, 6.0, C_NEGRO, d("BME", "tira de 4 pines (VIN, GND, SCL, SDA) que levanta el módulo"))
        dr.pieza("BME280_Modulo", 13, 1, 13, 10, 1.6, C_PCB_MORADA, d("BME", "módulo de 13 × 10 mm con el sensor de presión, temperatura y humedad"), base=dr.top + 6.0)
        dr.pieza("BME280_Sensor", 18, 5, 2.5, 2.5, 0.9, C_METAL, d("BME", "sensor Bosch BME280"), base=dr.top + 7.6)
        A["BME"] = dr.p(23.0, 2.75, 7.8)

    sx = bx0 + 74
    st = Placa(doc, yb, "STM32", sx, bz0 + 14, 53, 21, 5, "#1d2a3a", d("MCU", "placa «Black Pill» con el STM32F401, USB-C y dos filas de 20 pines"))
    st.pieza("Chip", 22, 7, 7, 7, 1.2, C_NEGRO, d("MCU", "microcontrolador STM32F401 (ARM Cortex-M4 a 84 MHz)"))
    st.pieza("USB", -1.5, 6.5, 6, 8, 3.2, C_METAL, d("MCU", "conector USB-C: alimentación y datos"))
    st.pieza("PinesArriba", 3, 18.5, 48, 2.5, 8.5, C_NEGRO, d("MCU", "fila superior de pines: relojes del sensor, OS, SPI"))
    st.pieza("PinesAbajo", 3, 0, 48, 2.5, 8.5, C_NEGRO, d("MCU", "fila inferior de pines: PWM del puente H, LED, 5V y GND"))
    for k, uu in (("fM", 12), ("OS", 22), ("SPI", 32), ("I2C", 42)):
        A["MCU." + k] = st.p(uu, 19.75, 9.1)
    for k, uu in (("5V", 6), ("PWM", 40), ("LED", 46)):
        A["MCU." + k] = st.p(uu, 1.25, 9.1)
    A["MCU.USB"] = (sx - 1.5, st.top + 1.6, bz0 + 14 + 10.5)

    hx, hz = P["puenteh_x"], P["puenteh_z"]
    hb = Placa(doc, yb, "PuenteH", hx, hz, 37, 26, 5, C_BAQUELITA, d("PuenteH", "baquelita con el módulo DRV8871 y el filtro LC"))
    y2 = hb.top + 2.5
    hb.pieza("Zocalos", 2, 2, 25, 20, 2.5, C_NEGRO, d("PuenteH", "tiras de pines"))
    hb.pieza("Modulo", 2, 2, 25, 20, 1.6, C_PCB_MORADA, d("PuenteH", "módulo DRV8871"), base=y2)
    hb.pieza("BornaPotencia", 3, 2.5, 10, 7.5, 10, C_BORNA, d("PuenteH", "borna de entrada: 12 V y GND"), base=y2 + 1.6)
    hb.pieza("BornaSalida", 15, 2.5, 10, 7.5, 10, C_BORNA, d("PuenteH", "borna de salida hacia el filtro"), base=y2 + 1.6)
    hb.pieza("PinesIN", 6, 19.5, 12.7, 2.5, 8.5, C_NEGRO, d("PuenteH", "pines IN1, IN2 y GND"), base=y2 + 1.6)
    hb.pieza("Bobina", 0, 0, 0, 0, 0, "#2a2a2a", d("PuenteH", "bobina del filtro LC"), forma=cilindro(4.5, 5.5, (hx + 32, hb.top, hz + 19), (0, 1, 0)))
    hb.pieza("Condensador", 0, 0, 0, 0, 0, "#1d3f8f", d("PuenteH", "condensador del filtro LC"), forma=cilindro(3.15, 11.0, (hx + 32, hb.top, hz + 7), (0, 1, 0)))
    A["PuenteH.VM"] = hb.p(8, 6.25, 2.5 + 1.6 + 10.6)
    A["PuenteH.IN"] = hb.p(12, 20.75, 2.5 + 1.6 + 9.1)
    A["PuenteH.OUT"] = hb.p(32, 19, 6.1)

    mxx, mzz = P["max_x"], P["max_z"]
    mb = Placa(doc, yb, "MAX31865", mxx, mzz, 28, 25, 5, C_PCB_MORADA, d("MAX", "placa del convertidor MAX31865 con la resistencia de referencia de 430 Ω"))
    mb.pieza("Chip", 10, 9, 5, 5, 1.2, C_NEGRO, d("MAX", "chip MAX31865"))
    mb.pieza("Bornas", 3, 17, 20, 7.5, 10, C_BORNA, d("MAX", "bornas de la Pt100: F+, RTD+, RTD−, F−"))
    mb.pieza("Pines", 3, 0.5, 20, 2.5, 8.5, C_NEGRO, d("MAX", "pines SPI: CS, SCK, SDI, SDO, 3V3, GND"))
    A["MAX.RTD"] = mb.p(13, 20.75, 10.6)
    A["MAX.SPI"] = mb.p(13, 1.75, 9.1)

    # --- Cables.
    ylo = lambda k: yb + 0.9 + 1.25 * (k % 3)
    yhi = lambda k: yb + 19.0 + 0.8 * k
    zc = lambda k: P["canal_z"] - 0.75 * k
    zs = P["canal_superior_z"]

    def franja(a_, b_, k):
        return [a_, (a_[0], yhi(k), a_[2]), (a_[0], yhi(k), zc(k)), (b_[0], yhi(k), zc(k)), (b_[0], yhi(k), b_[2]), b_]

    def desde_franja(a_, xr, cola, k):
        y0 = ylo(k)
        return [a_, (a_[0], yhi(k), a_[2]), (a_[0], yhi(k), zc(k)), (a_[0], y0, zc(k)), (xr, y0, zc(k)), (xr, y0, cola[0][2])] + cola

    def desde_arriba(a_, xr, cola, k):
        """Desde una placa de la zona alta (puente H, MAX31865): sale por encima de su canto superior."""
        y0 = ylo(k)
        return [a_, (a_[0], yhi(k), a_[2]), (a_[0], yhi(k), zs), (a_[0], y0, zs), (xr, y0, zs), (xr, y0, cola[0][2])] + cola

    def sensor(k, dy):
        xr = P["sensor_cable_x"] + 1.5 * (k % 3)
        return [(xr, ylo(k), ca.z), (xr, ca.y + dy, ca.z), (ca.x, ca.y + dy, ca.z)]

    zp = mz + ep / 2
    pel = [(-33.0, ylo(10), zp), (-33.0, -lp / 2 + 3, zp), (xp - 0.9, -lp / 2 + 3, zp)]
    ven = [(-35.0, ylo(11), zv + hv / 2), (-35.0, -ld / 2 + 8, zv + hv / 2), (xs - 0.9, -ld / 2 + 8, zv + hv / 2)]
    pt100 = [(-31.0, ylo(7), mz / 2), (-31.0, 0.0, mz / 2), (tip - lpt - 0.8, 0.0, mz / 2)]
    ledc = [(-37.0, ylo(13), led_fin[2]), (-37.0, 0.0, led_fin[2]), led_fin]
    usb = A["MCU.USB"]
    rutas = {
        1: franja(A["Entrada"], A["Regulador.in"], 0),
        2: franja(A["Entrada"], A["PuenteH.VM"], 1),
        3: franja(A["Regulador.out"], A["Driver.5V"], 2),
        4: franja(A["Driver.GND"], A["MCU.5V"], 3),
        5: desde_franja(A["Driver.5V"], P["sensor_cable_x"] + 1.5 * (4 % 3), sensor(4, 1.4), 4),
        6: desde_franja(A["MCU.fM"], P["sensor_cable_x"] + 1.5 * (5 % 3), sensor(5, 0.0), 5),
        7: desde_franja(A["MCU.OS"], P["sensor_cable_x"] + 1.5 * (6 % 3), sensor(6, -1.4), 6),
        8: desde_arriba(A["MAX.RTD"], -31.0, pt100, 7),
        9: franja(A["MAX.SPI"], A["MCU.SPI"], 8),
        10: franja(A["MCU.PWM"], A["PuenteH.IN"], 9),
        11: desde_arriba(A["PuenteH.OUT"], -33.0, pel, 10),
        12: desde_franja(A["Entrada"], -35.0, ven, 11),
        13: franja(A["MCU.LED"], A["Driver.EN"], 12),
        14: desde_franja(A["Driver.LEDp"], -37.0, ledc, 13),
        15: [usb, (usb[0] - 3.0, usb[1], usb[2]), (usb[0] - 3.0, usb[1], bz0 - 12.0)],
    }
    if "BME" in A:
        rutas[16] = franja(A["BME"], A["MCU.I2C"], 14)
    cables_sh = []
    for i, cx in enumerate(E["conexiones"], start=1):
        rr = 0.9 if cx["tipo"] in ("potencia", "datos") else 0.6
        de = comp.get(cx["de"], {}).get("nombre", cx["de"])
        aa = comp.get(cx["a"], {}).get("nombre", "el ordenador" if cx["a"] == "PC" else cx["a"])
        cables_sh.append(tubo(rutas[i], rr))
        solido(doc, "Cable_%02d" % i, cables_sh[-1], "Cables", "Cable %d — %s: de %s a %s. %s" % (i, cx["senal"], de, aa, cx["explicacion"]),
               cx["color"], rol="cable", material="")
    # Deflector entre la electrónica y la óptica (como en el M2): el aire que calientan las placas no sube
    # hasta la montura. Los cables lo atraviesan por agujeros a su medida.
    placas = ("Regulador5V", "DriverLED", "STM32", "PuenteH", "MAX31865", "Entrada12V")
    zt = max(ob.Shape.BoundBox.ZMax for ob in doc.Objects if getattr(ob, "OrtmkGrupo", "") in placas and ob.OrtmkRol != "cable")
    zo = min(ob.Shape.BoundBox.ZMin for ob in doc.Objects
             if getattr(ob, "OrtmkRol", "") not in ("", "cable", "panel", "electronica", "soporte") and ob.Shape.BoundBox.ZMin > zt)
    ed = P["espesor_deflector"]
    zd = 0.5 * (zt + zo) - ed / 2
    defl = caja(bx0 + 3, yb, zd, bx1 - bx0 - 6, -1.0 - yb, ed)
    for c in cables_sh:
        defl = defl.cut(c)
    # Recortes donde lo atraviesan el tubo de la lente y el soporte del sensor.
    for ob in doc.Objects:
        if getattr(ob, "OrtmkRol", "") not in ("", "cable", "panel") and ob.Shape.BoundBox.intersect(defl.BoundBox):
            if defl.common(ob.Shape).Volume > 1e-6:
                defl = defl.cut(ob.Shape)
    solido(doc, "Deflector", defl, "Deflector",
           "Deflector de chapa de aluminio de %.1f mm sobre la electrónica (z = %.0f mm): el aire que calientan las placas no sube hasta la montura" % (ed, zd),
           "#aeb6bf", rol="deflector", material="aluminio")
    print("deflector M3: placas hasta z = %.1f, óptica desde z = %.1f, deflector en z = %.1f" % (zt, zo, zd), flush=True)
    doc.recompute()
    colorear(doc)
    return doc


def main():
    G = json.load(open(GEOM, encoding="utf-8"))
    P = json.load(open(PARAMS, encoding="utf-8"))
    doc = build(G, P)
    roles = comprobar(doc, "M3")
    guardar(doc, roles, OUT, "M3")


main()
if App.GuiUp and os.environ.get("ORTMK_SALIR", "1") == "1":
    os._exit(0)
