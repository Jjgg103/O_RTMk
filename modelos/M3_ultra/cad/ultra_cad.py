# O_RTMk — Modelo M3 ultra (compacto, FPGA): construye el CAD en FreeCAD.
#
# Autor: Juan José García Gil. Desarrollado con la ayuda de Claude (Anthropic).
#
#   engine/cmake-build-release/ortmk geometria --config modelos/M3_ultra/instrumento.json \
#       --salida modelos/M3_ultra/cad/geometria_ultra.json
#   freecadcmd modelos/M3_ultra/cad/ultra_cad.py      (sin colores en el .FCStd)
#   freecad modelos/M3_ultra/cad/ultra_cad.py         (con colores; se cierra solo; ORTMK_SALIR=0 lo deja abierto)
#
# Dos fuentes, para que el CAD y el motor sean el mismo instrumento:
#   · la óptica, de geometria_ultra.json (prisma N-SF11 de 14 mm, LED con filtro de 3 nm, lente f ≈ 39 mm,
#     sensor TCD1304 en su plano focal);
#   · la celda, de ../celda.json: cada región (r, z) del modelo axisimétrico del motor se revoluciona
#     alrededor del eje Z (las que se declaran después tapan a las anteriores, como en el motor). El prisma
#     es el trapecio real, rectificado a Ø14 en las aristas para caber en el cilindro r = 7 mm del modelo.
# Además: canales de luz con ventanas de zafiro en el cilindro exterior, dos láseres de 808 nm por ±Y,
# Peltier anular con disipador pasivo encima, capilares hasta un colector con las válvulas y el MS5837,
# y la electrónica en dos medias protoboards bajo una placa de aluminio, unidas a la celda y al sensor por
# dos cables planos.
#
# Coordenadas: el plano de incidencia del motor (x, y) es el plano XZ (X = x, Z = y); la cara de medida
# está en Z = 0, el eje de la celda es Z y el prisma cuelga por debajo.
#
# Roles: la celda usa roles propios («celda», «muestra_celda», «optica»…) y no los del modelo térmico 2D
# (prisma, muestra, base…): su térmica es la de «ortmk celda», no la del M1–M3.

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
from cad_comun import (C_ALU, C_ANODIZADO, C_LATON, C_METAL, C_NEGRO, C_PCB_AZUL, C_PCB_MORADA, C_PCB_VERDE,  # noqa: E402
                       V, caja, caja_orientada, cilindro, colorear, comprobar, guardar, solido, tubo)

GEOM = os.environ.get("ORTMK_GEOMETRIA", os.path.join(HERE, "geometria_ultra.json"))
CELDA = os.path.join(HERE, "..", "celda.json")
ELECTRONICA = os.path.join(HERE, "..", "electronica.json")
OUT = os.environ.get("ORTMK_FCSTD", os.path.join(HERE, "M3_ultra.FCStd"))

# Cotas de la caja y de los dos niveles (mm).
Z_PLACA = -60.0          # cara superior de la placa de aluminio (banco óptico)
E_PLACA = 3.0
Z_SUELO = -90.0          # cara superior del suelo de la caja
BB_ALTO = 8.5            # protoboard
CAJA = (-35.0, 72.0, -62.0, 62.0, -92.0, 45.0)   # x0, x1, y0, y1, z0, z1
PARED = 2.0


def anillo(r0, r1, z0, z1):
    s = Part.makeCylinder(r1, z1 - z0, V(0, 0, z0))
    if r0 > 0:
        s = s.cut(Part.makeCylinder(r0, z1 - z0, V(0, 0, z0)))
    return s


def a_lo_largo(origen, eje, s0, s1, r):
    """Cilindro de radio r sobre un eje del plano XZ, entre las abscisas s0 y s1."""
    return cilindro(r, s1 - s0, (origen[0] + eje[0] * s0, 0.0, origen[1] + eje[1] * s0), (eje[0], 0, eje[1]))


def build(G, CE, E):
    doc = App.newDocument("M3_ultra")
    comp = {c["id"]: c for c in E["componentes"]}

    def d(cid, texto):
        return comp[cid]["nombre"] + ": " + texto

    # ------------------------------------------------------------------ óptica (del motor)
    pr = G["prisma"]
    prof = pr["profundidad_mm"]
    poly = [App.Vector(x, -prof / 2, z) for x, z in pr["poligono"]]
    prisma = Part.Face(Part.makePolygon(poly + [poly[0]])).extrude(App.Vector(0, prof, 0))
    r_prisma = max(reg["r_mm"][1] for reg in CE["regiones"] if reg["rol"] == "prisma")
    prisma = prisma.common(Part.makeCylinder(r_prisma, 20, V(0, 0, -10)))
    led, le, se = G["led"], G["lente"], G["sensor"]
    e = led["eje"]
    dist = G["instrumento"]["fuente"]["distancia_mm"]
    Ent = (led["posicion"][0] - e[0] * dist, led["posicion"][1] - e[1] * dist)
    a = le["eje"]
    Lc = le["centro"]
    fl = le["focal_mm"]
    dl = G["instrumento"]["lente"]["distancia_mm"]
    Sal = (Lc[0] - a[0] * dl, Lc[1] - a[1] * dl)                 # punto de salida en el prisma

    canal_led = a_lo_largo(Ent, e, 0.0, 30.0, 2.5)
    canal_lente = a_lo_largo(Sal, a, 0.0, dl - 1.6, 2.5)
    y_laser = 3.75
    canales_laser = [cilindro(1.0, 12.0, (0, s * 4.5, y_laser), (0, s, 0)) for s in (1, -1)]
    # Tubos del LED y de la lente (envolventes, para recortar el aislante).
    tubo_led_env = a_lo_largo(Ent, e, 9.0, dist + 8.0, 8.0)
    tubo_lente_env = a_lo_largo(Lc, a, -1.6, fl - 2.0, 9.0)

    # ------------------------------------------------------------------ celda (de celda.json)
    regs = CE["regiones"]
    formas = []
    for reg in regs:
        r0, r1 = reg["r_mm"]
        z0, z1 = reg["z_mm"]
        formas.append(prisma if reg["rol"] == "prisma" else anillo(r0, r1, z0, z1))
    # Cada región menos las que se declaran después (que la tapan).
    finales = []
    for i, reg in enumerate(regs):
        s = formas[i]
        for j in range(i + 1, len(regs)):
            if s.BoundBox.intersect(formas[j].BoundBox):
                s = s.cut(formas[j])
        finales.append(s)

    # Capilares (entrada, salida y presión), por el agujero central de la Peltier.
    tapa_z = max(reg["z_mm"][1] for reg in regs if reg["rol"] == "muestra")
    z_frio = max(reg["z_mm"][1] for reg in regs if reg["rol"] == "frio")
    e_pel, l_pel, r_agujero = 3.3, 15.0, 2.0
    h_dis, l_dis = 12.0, 30.0
    z_dis = z_frio + e_pel
    z_col = z_dis + h_dis
    capilares_xy = ((-1.0, 0.0), (1.0, 0.0), (0.0, 1.3))
    capilares = [cilindro(0.45, z_col - tapa_z, (x, y, tapa_z), (0, 0, 1)) for x, y in capilares_xy]
    # Termistores y piezoeléctricos.
    ntc_in = Part.makeSphere(0.4, V(0, 4.0, 0.5))
    ntc_out = Part.makeSphere(0.5, V(7.07, 7.07, 5.0))
    piezos = [cilindro(1.2, 0.4, (s * 6.0, 0, 1.0), (0, 0, 1)) for s in (1, -1)]
    peltier = caja(-l_pel / 2, -l_pel / 2, z_frio, l_pel, l_pel, e_pel).cut(cilindro(r_agujero, e_pel, (0, 0, z_frio), (0, 0, 1)))
    disip = caja(-l_dis / 2, -l_dis / 2, z_dis, l_dis, l_dis, 3.0)
    for k in range(7):
        disip = disip.fuse(caja(-l_dis / 2 + k * 4.5, -l_dis / 2, z_dis + 3.0, 1.5, l_dis, h_dis - 3.0))
    disip = disip.removeSplitter().cut(cilindro(r_agujero, h_dis, (0, 0, z_dis), (0, 0, 1)))

    huecos = [canal_led, canal_lente] + canales_laser
    nombres = {
        "aislante": ("Aislante", "Aislante", "Manta de aerogel alrededor del cilindro exterior: lo aísla del aire de la sala", "#e9eef2", 0.18),
        "exterior": ("CilindroExterior", "Celda", "Cilindro exterior de aluminio torneado: lo enfría la Peltier por la tapa y aloja las ventanas de zafiro", C_ALU, 0.35),
        "frio": ("TapaFria", "Celda", "Tapa fría del cilindro exterior: la cara fría de la Peltier apoya en ella", "#a9b4c2", 0.6),
        "gas": ("Nitrogeno", "Celda", "Nitrógeno seco en el hueco entre los cilindros: aísla el interior del exterior y evita que se condense agua", "#cfe8ff", 0.10),
        "soporte": ("AnilloPEEK", "Celda", "Anillo de PEEK: sujeta el manguito del prisma en el cilindro exterior conduciendo muy poco calor", "#d8c9a3", 1.0),
        "prisma": ("Prisma", "Prisma", "", "#7fd3ff", 0.45),
        "interior": ("CilindroInterior", "Celda", "Cilindro interior de cobre dorado (manguito del prisma, brida, tubo y tapa): encierra la muestra y reparte el calor del láser", "#d4a24c", 0.55),
        "absorbedor": ("BandaAbsorbente", "Celda", "Banda negra del cilindro interior: absorbe la luz de los láseres de 808 nm", "#1a1a1a", 1.0),
        "muestra": ("Muestra", "Muestra", "Líquido a medir encerrado en el cilindro interior (%.0f µL), en contacto con la cara de medida", "#2f6fff", 0.75),
    }
    rol_cad = {"prisma": "optica", "muestra": "muestra_celda", "gas": "gas_celda", "aislante": "aislante"}
    vol_muestra = None
    piezas_celda = {}
    for reg, s in zip(regs, finales):
        rol = reg["rol"]
        if rol in ("exterior", "frio", "soporte", "interior", "aislante", "gas"):
            for h in huecos:
                if s.BoundBox.intersect(h.BoundBox):
                    s = s.cut(h)
        if rol == "aislante":
            for h in (tubo_led_env, tubo_lente_env, peltier, disip):
                s = s.cut(h)
        if rol in ("gas", "exterior", "frio", "interior", "aislante"):
            for c in capilares:
                if s.BoundBox.intersect(c.BoundBox):
                    s = s.cut(c)
        if rol == "interior":
            s = s.cut(ntc_in)
        if rol == "exterior":
            s = s.cut(ntc_out).cut(a_lo_largo(Lc, a, -2.0, 2.0, 6.6))   # rebaje para el borde de la lente
        if rol == "gas":
            for p in piezos:
                s = s.cut(p)
        if rol == "muestra":
            for c in capilares:
                s = s.cut(c)
            vol_muestra = s.Volume
        piezas_celda.setdefault(rol, []).append(s)
    for rol, lista in piezas_celda.items():
        s = lista[0] if len(lista) == 1 else lista[0].fuse(lista[1:]).removeSplitter()
        nombre, grupo, desc, color, alfa = nombres[rol]
        if rol == "prisma":
            desc = ("Prisma de %s a medida: trapecio con β = %.1f°, cara de medida de %.0f mm, %.1f mm de alto y %.0f mm de largo, "
                    "rectificado a Ø%.0f en las aristas para entrar en la celda; pulido λ/4" % (
                        pr["vidrio"], pr["beta_deg"], pr["poligono"][1][0] - pr["poligono"][0][0], -pr["poligono"][2][1], prof, 2 * r_prisma))
        if rol == "muestra":
            desc = desc % (s.Volume)
        reg0 = next(r for r in regs if r["rol"] == rol)
        solido(doc, nombre, s, grupo, desc, color, rol=rol_cad.get(rol, "celda"), material=reg0.get("material", ""), alfa=alfa)

    # Ventanas de zafiro: el canal de luz donde atraviesa el cilindro exterior.
    ext0 = formas[[r["rol"] for r in regs].index("exterior")]
    gas0 = formas[[r["rol"] for r in regs].index("gas")]
    pared = ext0.cut(gas0)
    for nombre, canal, texto in (("VentanaLED", canal_led, "entrada de la luz del LED"), ("VentanaLente", canal_lente, "salida de la luz hacia la lente"),
                                 ("VentanaLaser1", canales_laser[0], "entrada del láser 1"), ("VentanaLaser2", canales_laser[1], "entrada del láser 2")):
        w = canal.common(pared)
        if w.Volume > 1e-3:
            solido(doc, nombre, w, "Ventanas", "Ventana de zafiro con antirreflejante en el cilindro exterior: " + texto, "#bfe8ff",
                   rol="optica", material="zafiro", alfa=0.5)
    solido(doc, "TermistorInterior", ntc_in, "Termistores", d("NTC", "termistor interior, embutido en la brida de cobre junto a la muestra"),
           "#f2f2f2", rol="sensor", material="")
    solido(doc, "TermistorExterior", ntc_out, "Termistores", d("NTC", "termistor exterior, en la pared del cilindro de aluminio"),
           "#f2f2f2", rol="sensor", material="")
    for k, p in enumerate(piezos, start=1):
        solido(doc, "Piezo%d" % k, p, "Piezo", d("Piezo", "disco piezoeléctrico de Ø2,4 mm pegado a la brida: ve los golpes de presión de la muestra"),
               "#c8b560", rol="sensor", material="")
    for k, c in enumerate(capilares):
        txt = ("capilar de entrada (viene del serpentín)", "capilar de salida", "capilar del sensor de presión MS5837")[k]
        solido(doc, "Capilar%d" % (k + 1), c, "Fluidica", d("ULN", txt + ", acero inoxidable Ø0,9 mm"), "#9aa3ad", rol="fluidica", material="acero_inox")

    # Peltier anular, disipador pasivo y colector con válvulas y MS5837.
    solido(doc, "Peltier", peltier, "Peltier", d("Peltier", "módulo Peltier de %.0f × %.0f mm con agujero central de Ø%.0f para los capilares" % (l_pel, l_pel, 2 * r_agujero)),
           "#eef0f2", rol="actuador", material="peltier_modulo")
    solido(doc, "Disipador", disip, "Peltier", d("Peltier", "disipador de aletas de %.0f × %.0f × %.0f mm, sin ventilador (unos 6 K/W)" % (l_dis, l_dis, h_dis)),
           "#8c96a3", rol="actuador", material="aluminio")
    col = caja(-7.0, -5.0, z_col, 14.0, 10.0, 6.0)
    for x, y in capilares_xy:
        col = col.cut(cilindro(0.45, 6.0, (x, y, z_col), (0, 0, 1)))
    solido(doc, "Colector", col, "Fluidica", d("ULN", "colector de PEEK: une los capilares con las válvulas, la bomba y el sensor de presión"),
           "#d8c9a3", rol="fluidica", material="PEEK")
    for k, x in enumerate((-4.0, 4.0)):
        v = cilindro(3.0, 10.0, (x, -1.0, z_col + 6.0), (0, 0, 1))
        solido(doc, "Valvula%d" % (k + 1), v, "Fluidica", d("ULN", ("válvula de entrada", "válvula de salida")[k] + ", solenoide de 5 V normalmente cerrada"),
               "#3c4148", rol="fluidica", material="")
    solido(doc, "MS5837", caja(-2.5, 2.5, z_col + 6.0, 5.0, 2.5, 3.0), "MS5837",
           d("MS5837", "sensor de 3,3 × 3,3 mm con su junta, sobre el capilar de presión"), "#f0f0f0", rol="sensor", material="")

    # Láseres de 808 nm por ±Y.
    for k, s in enumerate((1, -1)):
        solido(doc, "Laser%d" % (k + 1), cilindro(4.0, 14.0, (0, s * 15.5, y_laser), (0, s, 0)), "Laser",
               d("Laser", "diodo de 808 nm y 200 mW con colimador, en un tubo de latón de Ø8 mm"), C_LATON, rol="actuador", material="")

    # ------------------------------------------------------------------ tubos del LED y de la lente, sensor
    def eje_e(s):
        return (Ent[0] + e[0] * s, 0.0, Ent[1] + e[1] * s)

    ev = (e[0], 0, e[1])
    s0, s1 = 9.0, dist + 8.0
    tf = cilindro(8.0, s1 - s0, eje_e(s0), ev).cut(cilindro(6.6, s1 - s0 - 2, eje_e(s0), ev))
    solido(doc, "TuboLED_Tubo", tf, "LED", d("LED", "tubo de aluminio anodizado negro Ø16 mm"), C_ANODIZADO, rol="optica", material="aluminio", alfa=0.35)
    solido(doc, "TuboLED_Filtro", cilindro(6.25, 3.0, eje_e(9.5), ev), "LED",
           d("LED", "filtro interferencial de 589,3 nm y 3 nm de ancho, Ø12,5 mm"), "#d9c27a", rol="optica", material="", alfa=0.7)
    solido(doc, "TuboLED_Difusor", cilindro(6.25, 1.2, eje_e(12.6), ev), "LED", d("LED", "difusor de vidrio opal"), "#f2f2f2",
           rol="optica", material="", alfa=0.8)
    solido(doc, "TuboLED_LED", cilindro(2.5, 5.0, eje_e(dist), ev).fuse(cilindro(2.9, 1.0, eje_e(dist + 5.0), ev)), "LED",
           d("LED", "LED ámbar de 590 nm y 5 mm"), "#f0a020", rol="optica", material="")

    def eje_a(s):
        return (Lc[0] + a[0] * s, 0.0, Lc[1] + a[1] * s)

    av = (a[0], 0, a[1])
    solido(doc, "Lente", cilindro(6.35, 3.2, eje_a(-1.6), av), "Lente",
           "Lente acromática de f = %.1f mm y Ø12,7 mm: lleva cada ángulo de salida del prisma a un píxel del sensor" % fl,
           "#bfe8ff", rol="optica", material="", alfa=0.55)
    tl = cilindro(9.0, fl - 2.0 + 1.6, eje_a(-1.6), av).cut(cilindro(7.4, fl - 2.0 + 1.6, eje_a(-1.6), av))
    tl = tl.cut(cilindro(6.35, 3.2, eje_a(-1.6), av))
    solido(doc, "TuboLente", tl, "Lente", "Tubo de aluminio anodizado negro Ø18 mm entre la lente y el sensor", C_ANODIZADO,
           rol="optica", material="aluminio", alfa=0.3)
    S, u = se["centro"], se["direccion_pixeles"]
    solido(doc, "Sensor", caja_orientada(S, u, -20.8, 41.6, -5.0, 10.0, -3.0, 3.0), "Sensor",
           d("Sensor", "TCD1304 (%.1f mm activos) en el plano focal de la lente" % se["longitud_activa_mm"]), "#2b2b2b", rol="sensor", material="")
    solido(doc, "PlacaSensor_PCB", caja_orientada(S, u, -27.0, 54.0, -12.0, 24.0, -4.6, 1.6), "Sensor",
           d("Sensor", "placa del sensor con el AD7980 y su referencia de tensión"), C_PCB_VERDE)
    solido(doc, "PlacaSensor_ADC", caja_orientada(S, u, 8.0, 5.0, 3.0, 5.0, -6.1, 1.5), "Sensor", d("Sensor", "ADC AD7980 de 16 bits"), C_NEGRO)
    solido(doc, "PlacaSensor_Conector", caja_orientada(S, u, -26.0, 4.0, -8.0, 16.0, -8.6, 4.0), "Sensor",
           d("Sensor", "conector del cable plano (12 vías)"), "#e0d6c0")
    con_sensor = caja_orientada(S, u, -26.0, 4.0, -8.0, 16.0, -8.6, 4.0).BoundBox

    # ------------------------------------------------------------------ banco óptico, soportes y caja
    zp = Z_PLACA
    placa = caja(CAJA[0] + PARED + 1, CAJA[2] + PARED + 1, zp - E_PLACA, CAJA[1] - CAJA[0] - 2 * PARED - 2, CAJA[3] - CAJA[2] - 2 * PARED - 2, E_PLACA)
    z_ais0 = min(r["z_mm"][0] for r in regs if r["rol"] == "aislante")
    solido(doc, "Columna", cilindro(5.0, z_ais0 - zp, (0, 0, zp), (0, 0, 1)), "Soportes",
           "Columna de PEEK Ø10 mm: sostiene la celda sobre la placa sin robarle calor", "#d8c9a3", rol="soporte", material="PEEK")

    def cuna(centro_s, origen, eje, r, ancho=8.0):
        c = (origen[0] + eje[0] * centro_s, origen[1] + eje[1] * centro_s)
        b = caja(c[0] - ancho / 2, -5.0, zp, ancho, 10.0, min(c[1], z_ais0) - zp)
        return b.cut(a_lo_largo(origen, eje, centro_s - 20, centro_s + 20, r))

    solido(doc, "CunaLED", cuna(15.0, Ent, e, 8.0), "Soportes", "Cuna de aluminio bajo el tubo del LED", C_ALU, rol="soporte", material="aluminio")
    solido(doc, "CunaLente", cuna(10.0, Lc, a, 9.0), "Soportes", "Cuna de aluminio bajo el tubo de la lente", C_ALU, rol="soporte", material="aluminio")
    tac = caja_orientada(S, u, -8.0, 16.0, -6.0, 12.0, -4.6 - 60.0, 60.0).common(caja(-30, -50, zp, CAJA[1] - PARED - 3 + 30, 100, 100))
    solido(doc, "TacoSensor", tac, "Soportes", "Taco de aluminio detrás de la placa del sensor", C_ALU, rol="soporte", material="aluminio")
    for k, s in enumerate((1, -1)):
        b = caja(-3.0, (22.0 if s > 0 else -28.0), zp, 6.0, 6.0, y_laser - zp).cut(cilindro(4.0, 80, (0, -40, y_laser), (0, 1, 0)))
        solido(doc, "SoporteLaser%d" % (k + 1), b, "Soportes", "Soporte de aluminio del láser %d" % (k + 1), C_ALU, rol="soporte", material="aluminio")

    # Bomba sobre la placa y su tubo hasta el colector.
    solido(doc, "Bomba", caja(-30.0, 15.0, zp, 20.0, 20.0, 20.0), "Fluidica", d("ULN", "bomba peristáltica de 5 V"), "#2a7a3a", rol="fluidica", material="")
    tubo_bomba = tubo([(-20.0, 25.0, zp + 20.0), (-20.0, 25.0, z_col + 3.0), (-12.0, 0.0, z_col + 3.0), (-7.0, 0.0, z_col + 3.0)], 1.0)
    solido(doc, "TuboBomba", tubo_bomba, "Fluidica", d("ULN", "tubo de silicona de la bomba al colector (pasa por el serpentín del cilindro exterior)"),
           "#e8e2d0", rol="cable", material="")

    # Placa de conexiones de la celda.
    unio = caja(20.0, 18.0, zp + 3.0, 12.0, 12.0, 1.6)
    solido(doc, "PlacaCelda_PCB", unio, "FFC", "Placa de conexiones de la celda: llegan los hilos de termistores, piezoeléctricos, láseres y Peltier y sale el cable plano",
           C_PCB_AZUL)
    seps = [cilindro(1.2, 3.0, (x, y, zp), (0, 0, 1)) for x in (21.5, 30.5) for y in (19.5, 28.5)]
    solido(doc, "PlacaCelda_Separadores", seps[0].multiFuse(seps[1:]), "FFC", "Separadores de latón", C_LATON, material="")
    solido(doc, "PlacaCelda_Conector", caja(22.0, 26.0, zp + 4.6, 8.0, 4.0, 3.0), "FFC", "Conector del cable plano de la celda", "#e0d6c0")

    # ------------------------------------------------------------------ protoboards y módulos (nivel inferior)
    zb = Z_SUELO
    zt = zb + BB_ALTO
    bb = {}
    for nombre, y0 in (("ProtoboardA", 1.0), ("ProtoboardB", -55.5)):
        s = caja(-20.0, y0, zb, 82.5, 54.5, BB_ALTO)
        s = s.cut(caja(-20.0, y0 + 26.0, zt - 2.0, 82.5, 2.5, 2.0))  # canal central
        bb[nombre] = s
        solido(doc, nombre, s, "Protoboard", "Media protoboard de 400 puntos: los módulos se pinchan y se unen con puentes rígidos cortados a medida",
               "#f4f4f0", rol="electronica", material="")

    def modulo(cid, nombre, x0, y0, lx, ly, alto, color, texto, chip=None, pines=True, grupo=None):
        """Módulo pinchado: tiras de pines (2,5 mm) + PCB + chip encima."""
        g = grupo or comp[cid]["grupos"][0]
        partes = []
        if pines:
            partes.append(solido(doc, nombre + "_Pines", caja(x0 + 1, y0 + 1, zt, lx - 2, ly - 2, 2.5), g,
                                 d(cid, "tiras de pines pinchadas en la protoboard"), C_NEGRO))
        zpcb = zt + (2.5 if pines else 0)
        partes.append(solido(doc, nombre + "_PCB", caja(x0, y0, zpcb, lx, ly, 1.6), g, d(cid, texto), color))
        if chip:
            cx, cy, cl, ca_, ch = chip
            partes.append(solido(doc, nombre + "_Chip", caja(x0 + cx, y0 + cy, zpcb + 1.6, cl, ca_, ch), g,
                                 d(cid, "circuito integrado"), C_NEGRO))
        return zpcb + 1.6

    modulo("FPGA", "CmodA7", -15.0, 19.4, 70.0, 17.8, 0, "#1d2a3a", "placa Cmod A7-35T en zócalo DIP de 48 pines, a caballo del canal",
           chip=(28.0, 3.9, 10.0, 10.0, 1.2))
    solido(doc, "CmodA7_USB", caja(-17.0, 24.3, zt + 4.1, 6.0, 8.0, 3.0), "FPGA", d("FPGA", "micro-USB: JTAG (UFBR) y UART"), C_METAL)
    modulo("ADS", "ADS1220", -15.0, 42.0, 20.0, 13.0, 0, C_PCB_MORADA, "módulo ADS1220", chip=(7.0, 4.0, 5.0, 5.0, 1.0))
    modulo("BME", "BME280", 10.0, 43.0, 13.0, 10.0, 0, C_PCB_MORADA, "módulo BME280", chip=(5.0, 3.5, 2.5, 2.5, 1.0))
    za = modulo("Piezo", "AmpPiezo", -15.0, 3.0, 20.0, 13.0, 0, C_PCB_VERDE, "amplificador de carga y comparador de ventana",
                chip=(6.0, 4.0, 8.0, 5.0, 1.5))
    modulo("LED", "DriverLED", 10.0, 3.0, 12.0, 10.0, 0, C_PCB_VERDE, "driver de corriente del LED", chip=(3.0, 3.0, 5.0, 4.0, 1.5))
    zf = modulo("FPGA", "ConectoresFFC", 30.0, 42.0, 30.0, 12.0, 0, C_PCB_VERDE, "adaptador de los dos cables planos (celda y sensor) a pines", grupo="FFC")
    solido(doc, "ConectoresFFC_Celda", caja(32.0, 44.0, zf, 10.0, 6.0, 3.0), "FFC", "Conector del cable plano de la celda", "#e0d6c0")
    solido(doc, "ConectoresFFC_Sensor", caja(47.0, 44.0, zf, 10.0, 6.0, 3.0), "FFC", "Conector del cable plano del sensor", "#e0d6c0")
    modulo("Fuente", "MB102", 29.0, -54.5, 33.0, 53.0, 0, "#c0392b", "módulo MB102: 5 V y 3,3 V a los raíles", chip=(20.0, 5.0, 8.0, 10.0, 6.0))
    solido(doc, "MB102_Jack", caja(52.0, -30.0, zt + 4.1, 9.0, 9.0, 11.0), "MB102", d("Fuente", "conector de la fuente de 5 V"), C_NEGRO)
    modulo("PuenteH", "DRV8874", 5.0, -21.0, 15.0, 18.0, 0, C_PCB_AZUL, "módulo Pololu DRV8874", chip=(5.0, 6.0, 5.0, 5.0, 1.0))
    for k, y0 in enumerate((-21.0, -46.0)):
        modulo("Laser", "DriverLaser%d" % (k + 1), -18.0, y0, 15.0, 18.0, 0, C_PCB_AZUL, "driver de corriente constante del láser %d" % (k + 1),
               chip=(4.0, 6.0, 6.0, 6.0, 2.0))
    modulo("ULN", "ULN2003", 5.0, -46.0, 20.0, 8.0, 0, C_NEGRO, "ULN2003 (DIP-16) para la bomba y las válvulas", pines=True)
    # Puentes rígidos cortados a medida, tumbados sobre la protoboard (de cada módulo a su fila de la FPGA).
    puentes = [(-10.0, 37.2, 42.0, "#ffd700", "ADS1220: CS, SCLK, DIN, DOUT, DRDY"), (-6.0, 37.2, 42.0, "#ffd700", None),
               (-2.0, 37.2, 42.0, "#ffd700", None), (13.0, 37.2, 43.0, "#17becf", "I²C: SCL y SDA (BME280 y, por el cable plano, MS5837)"),
               (16.0, 37.2, 43.0, "#17becf", None), (35.0, 37.2, 42.0, "#1f77b4", "señales del cable plano de la celda"),
               (40.0, 37.2, 42.0, "#1f77b4", None), (50.0, 37.2, 42.0, "#1f77b4", "señales del cable plano del sensor"),
               (-10.0, 16.0, 19.4, "#bcbd22", "pulso de los piezoeléctricos"), (15.0, 13.0, 19.4, "#ffd700", "encendido del LED"),
               (-12.0, -3.0, 19.4, "#d62728", "PWM de los láseres"), (-8.0, -3.0, 19.4, "#d62728", None),
               (10.0, -3.0, 19.4, "#ffd700", "PH y EN del DRV8874"), (14.0, -3.0, 19.4, "#ffd700", None),
               (20.0, -38.0, 19.4, "#2ca02c", "bomba y válvulas (ULN2003)")]
    for k, (x, y0_, y1_, color, texto) in enumerate(puentes, start=1):
        solido(doc, "Puente_%02d" % k, caja(x, y0_, zt, 0.6, y1_ - y0_, 0.6), "Puentes",
               "Puente rígido %d%s" % (k, (": " + texto) if texto else ""), color, rol="cable", material="")

    # Cables planos: celda → protoboard y sensor → protoboard (atraviesan la placa).
    z_vuelo = zb + BB_ALTO + 12.0
    ffc1 = tubo([(26.0, 30.0, zp + 6.1), (26.0, 33.0, zp + 6.1), (26.0, 33.0, z_vuelo), (37.0, 47.0, z_vuelo), (37.0, 47.0, zf + 3.0)], 0.8)
    cs = con_sensor.Center
    ffc2 = tubo([(cs.x, cs.y, con_sensor.ZMin), (cs.x, cs.y, z_vuelo + 1.6), (52.0, 47.0, z_vuelo + 1.6), (52.0, 47.0, zf + 3.0)], 0.8)
    ffc0 = tubo([(8.0, 13.6, -10.0), (8.0, 24.0, -10.0), (24.0, 24.0, -10.0), (24.0, 24.0, zp + 4.6)], 0.8)
    for k, (nombre, sh, texto) in enumerate((("FFC_Celda", ffc1, "cable plano de 16 vías de la celda a la protoboard"),
                                              ("FFC_Sensor", ffc2, "cable plano de 12 vías del sensor a la protoboard"),
                                              ("Hilos_Celda", ffc0, "mazo de hilos finos de la celda (termistores, piezoeléctricos, láseres y Peltier) a su placa de conexiones"))):
        solido(doc, nombre, sh, "FFC", texto, "#d9b44a" if k < 2 else "#7f7f7f", rol="cable", material="")
        placa = placa.cut(sh) if sh.BoundBox.ZMin < zp else placa
    # Agujeros de la placa para los cables planos (holgados).
    placa = placa.cut(caja(24.0, 31.0, zp - E_PLACA, 4.0, 4.0, E_PLACA)).cut(caja(cs.x - 2.0, cs.y - 2.0, zp - E_PLACA, 4.0, 4.0, E_PLACA))
    solido(doc, "PlacaBanco", placa, "Caja", "Placa de aluminio de 3 mm (banco óptico): la celda, los tubos y el sensor arriba; la electrónica debajo",
           C_ANODIZADO, rol="panel", material="aluminio")
    for x in (CAJA[0] + PARED + 4, CAJA[1] - PARED - 4):
        for y in (CAJA[2] + PARED + 4, CAJA[3] - PARED - 4):
            solido(doc, "Columna_%d_%d" % (x, y), cilindro(2.5, zp - E_PLACA - zb, (x, y, zb), (0, 0, 1)), "Caja",
                   "Separador de latón M3 entre el suelo y la placa", C_LATON, rol="soporte", material="")
    x0, x1, y0, y1, z0, z1 = CAJA
    caja_sh = caja(x0, y0, z0, x1 - x0, y1 - y0, z1 - z0).cut(caja(x0 + PARED, y0 + PARED, z0 + PARED, x1 - x0 - 2 * PARED, y1 - y0 - 2 * PARED, z1 - z0))
    solido(doc, "Caja", caja_sh, "Caja", "Caja de PETG impresa (%.0f × %.0f × %.0f mm), abierta por arriba para la tapa" % (x1 - x0, y1 - y0, z1 - z0),
           "#5c6670", rol="panel", material="", alfa=0.12)
    doc.recompute()
    colorear(doc)
    print("M3 ultra: muestra %.0f µL, caja %.0f × %.0f × %.0f mm" % (vol_muestra or 0, x1 - x0, y1 - y0, z1 - z0), flush=True)
    return doc


def main():
    G = json.load(open(GEOM, encoding="utf-8"))
    CE = json.load(open(CELDA, encoding="utf-8"))
    E = json.load(open(ELECTRONICA, encoding="utf-8"))
    doc = build(G, CE, E)
    roles = comprobar(doc, "M3 ultra")
    guardar(doc, roles, OUT, "M3 ultra")


main()
if App.GuiUp and os.environ.get("ORTMK_SALIR", "1") == "1":
    os._exit(0)
