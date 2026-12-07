# O_RTMk — exporta un diseño de FreeCAD al JSON que lee el motor (CAD → motor).
#
# Autor: Juan José García Gil. Desarrollado con la ayuda de Claude (Anthropic).
#
#   ORTMK_FCSTD=modelos/M2_intermedio/cad/M2_intermedio.FCStd freecadcmd modelos/comun/exportar_diseno.py
#   (escribe diseno.json en la carpeta del modelo, la que contiene cad/; sin ORTMK_FCSTD exporta el M1)
#   En FreeCAD con el documento abierto: Macro → Ejecutar (exporta el documento activo).
#
# Vale para todos los modelos: M1 (pantalla con regla) y M2 (sensor de línea «detector», Peltier y
# disipador con control PID).
#
# Se exporta lo que hay en el CAD, no los parámetros de partida: la sección real de cada pieza por
# el plano y = 0, su profundidad efectiva (volumen / área de la sección), y la posición y orientación del láser, la varilla, la pantalla y
# la sonda. Cada objeto se identifica por su propiedad OrtmkRol (prisma, muestra, base, termometro,
# laser, varilla, pantalla o detector, peltier, disipador, electronica, soporte, panel) y su material por OrtmkMaterial. Para la vista 3D de la
# interfaz y la plantilla de montaje se exporta además la malla, las aristas, la silueta y el color.
# Las piezas que no están en la sección pero tocan una pieza térmica (panel, tacos, soportes) se exportan
# como «anclajes»: el motor las trata como nudos con su masa, su pérdida al aire y el área de cada contacto.

import json
import math
import os

import FreeCAD as App
import MeshPart

try:
    HERE = os.path.dirname(os.path.abspath(__file__))
except NameError:
    HERE = App.getUserMacroDir(True)
SRC = os.environ.get("ORTMK_FCSTD", os.path.join(os.path.dirname(HERE), "M1_minimo", "cad", "M1_minimo.FCStd"))
DST = os.environ.get("ORTMK_DISENO")  # por defecto: <carpeta del modelo>/diseno.json

# Piezas que entran en el modelo térmico (sección por y = 0).
BODIES = ("prisma", "muestra", "base", "termometro", "peltier", "disipador")
# Piezas que nunca son anclajes térmicos: las de la sección, las que no tienen masa térmica relevante o
# las que el motor ya trata de otra forma (mejillas).
NO_ANCLAJE = BODIES + ("cable", "electronica", "laser", "detector", "varilla", "pantalla", "mejilla", "led", "lente", "filtro")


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
    # Desviación lineal de 0,15 mm y angular de 0,5 rad: sin el límite angular, las piezas pequeñas y
    # redondas (cables, esferas) salen con miles de triángulos.
    m = MeshPart.meshFromShape(Shape=sh, LinearDeflection=0.15, AngularDeflection=0.5)
    pts, tris = m.Topology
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
        "nombre": o.Label, "rol": o.OrtmkRol, "grupo": getattr(o, "OrtmkGrupo", "") or o.Label,
        "material": getattr(o, "OrtmkMaterial", ""),
        "color": getattr(o, "OrtmkColor", "#cccccc"), "alfa": getattr(o, "OrtmkAlfa", 1.0),
        "descripcion": getattr(o, "OrtmkDescripcion", ""),
        "vertices": [[r6(q.x), r6(q.y), r6(q.z)] for q in pts], "triangulos": [list(t) for t in tris],
        "aristas": aristas, "silueta_xz": silueta,
        "volumen_mm3": r6(sh.Volume),
        "caja": [r6(bb.XMin), r6(bb.YMin), r6(bb.ZMin), r6(bb.XMax), r6(bb.YMax), r6(bb.ZMax)],
    }


def anclaje(o, cuerpos):
    """Pieza fuera de la sección que toca piezas térmicas (panel, tacos, soportes): área y huella xz de cada
    contacto, superficie al aire y espesor normal al contacto. None si no toca ninguna."""
    sh = o.Shape
    contactos, total = [], 0.0
    espesor = None
    for b in cuerpos:
        if sh.distToShape(b.Shape)[0] > 1e-3:
            continue
        area, caja, cara_y = 0.0, None, True
        for fa in sh.Faces:
            if fa.distToShape(b.Shape)[0] > 1e-3:
                continue
            for fb in b.Shape.Faces:
                if fa.distToShape(fb)[0] > 1e-3:
                    continue
                try:
                    c = fa.common(fb)
                except Exception:
                    continue
                if c.Area < 1e-3:
                    continue
                area += c.Area
                bb = c.BoundBox
                caja = bb if caja is None else caja.united(bb)
                n = fa.normalAt(*fa.Surface.parameter(c.Faces[0].CenterOfMass)) if c.Faces else fa.normalAt(0, 0)
                eje = max(range(3), key=lambda k: abs((n.x, n.y, n.z)[k]))
                cara_y = cara_y and eje == 1
                if espesor is None:
                    espesor = (sh.BoundBox.XLength, sh.BoundBox.YLength, sh.BoundBox.ZLength)[eje]
        if area > 1e-2:
            total += area
            contactos.append({"rol": b.OrtmkRol, "pieza": b.Label, "area_mm2": r6(area),
                              "caja_xz": [r6(caja.XMin), r6(caja.ZMin), r6(caja.XMax), r6(caja.ZMax)], "cara_y": cara_y})
    if not contactos:
        return None
    return {"nombre": o.Label, "rol": o.OrtmkRol, "material": o.OrtmkMaterial, "volumen_mm3": r6(sh.Volume),
            "area_aire_mm2": r6(max(0.0, sh.Area - total)), "espesor_mm": r6(espesor or 1.0), "contactos": contactos}


def area_poligono(p):
    return abs(sum(p[i - 1][0] * p[i][1] - p[i][0] * p[i - 1][1] for i in range(len(p)))) / 2


SELLMEIER = {  # para el índice del prisma al pasar la posición del LED a ángulo de iluminación
    "N-BK7": ((1.03961212, 0.231792344, 1.01046945), (0.00600069867, 0.0200179144, 103.560653)),
    "N-SF11": ((1.73759695, 0.313747346, 1.89878101), (0.013188707, 0.0623068142, 155.23629)),
}


def optica_del_cad(doc, ins, g):
    """Ajusta «instrumento» a la colocación real de la lente, el sensor y el LED en el CAD.

    El CAD se construye con la geometría nominal (g, de cad/geometria_*.json) y cada pieza con la colocación
    identidad; si en FreeCAD se mueve o se gira una pieza, su Placement lo dice. Aquí se aplica ese Placement a
    los puntos y ejes nominales y se traduce a los parámetros del motor:
      lente girada → «eje_deg»; lente movida a lo largo del eje → «distancia_mm»;
      sensor movido en su línea → «pixel_eje» (píxel por el que pasa el eje de la lente);
      sensor fuera del plano focal (o lente movida) → «desenfoque_px» (σ añadida = |Δ|·D/(4f) en píxeles);
      LED movido → «fuente.distancia_mm» y «fuente.centro_angular_deg».
    Lo que el motor no representa (lente desplazada de lado, sensor inclinado) se avisa y se apunta en
    «optica_cad». Devuelve (instrumento ajustado, informe)."""
    import copy
    ins = copy.deepcopy(ins)
    inf = {"cambios": [], "avisos": []}

    def obj(*nombres):
        for nombre in nombres:
            o = doc.getObject(nombre) or next((o for o in doc.Objects if o.Label == nombre), None)
            if o is not None:
                return o
        return None

    def delta(o):
        """Movimiento de la pieza desde que se construyó (identidad si no se ha movido o si el CAD es anterior
        a la propiedad OrtmkColocacionNominal)."""
        if o is None or not hasattr(o, "OrtmkColocacionNominal"):
            if o is not None:
                inf["avisos"].append("«%s» no guarda su colocación nominal (CAD antiguo): reconstruya el CAD" % o.Label)
            return App.Placement()
        return o.Placement.multiply(o.OrtmkColocacionNominal.inverse())

    def mover(pl, p):
        v = pl.multVec(App.Vector(p[0], 0, p[1]))
        return (v.x, v.z)

    def girar(pl, d):
        v = pl.Rotation.multVec(App.Vector(d[0], 0, d[1]))
        n = math.hypot(v.x, v.z)
        return (v.x / n, v.z / n)

    def dot(a, b):
        return a[0] * b[0] + a[1] * b[1]

    def cross(a, b):
        return a[0] * b[1] - a[1] * b[0]

    def poner(seccion, clave, valor, nominal, unidad):
        if abs(valor - nominal) > 1e-6:
            ins[seccion][clave] = valor
            inf["cambios"].append("%s.%s: %.4g → %.4g %s" % (seccion, clave, nominal, valor, unidad))

    b = math.radians(ins["prisma"]["beta_deg"])
    nrm, tng = (math.sin(b), -math.cos(b)), (math.cos(b), math.sin(b))
    lente, sensor, fuente = ins["lente"], ins["sensor"], ins["fuente"]
    f, D = lente["focal_mm"], lente.get("apertura_mm", 12.7)
    paso = sensor["paso_um"] * 1e-3

    # Lente.
    oL, oS, oE = obj("TuboLente_Lente", "Lente"), obj("Sensor"), obj("TuboFuente_LED", "TuboLED_LED")   # M3 / M3 ultra
    Lc0, a0 = g["lente"]["centro"], g["lente"]["eje"]
    E0 = (Lc0[0] - a0[0] * lente["distancia_mm"], Lc0[1] - a0[1] * lente["distancia_mm"])
    dL, dS, dE = delta(oL), delta(oS), delta(oE)
    Lc, a = mover(dL, Lc0), girar(dL, a0)
    psi = math.atan2(dot(a, tng), dot(a, nrm))
    poner("lente", "eje_deg", math.degrees(psi), lente.get("eje_deg", 0.0), "°")
    rel = (Lc[0] - E0[0], Lc[1] - E0[1])
    poner("lente", "distancia_mm", dot(rel, a), lente["distancia_mm"], "mm")
    lateral = cross(rel, a)
    if abs(lateral) > 0.05:
        inf["avisos"].append("la lente está desplazada %.2f mm de lado respecto a su eje: el motor no lo modela" % lateral)

    # Sensor: dónde corta el eje de la lente a la fila de píxeles y a qué distancia de la lente.
    S0, u0 = g["sensor"]["centro"], g["sensor"]["direccion_pixeles"]
    S, u = mover(dS, S0), girar(dS, u0)
    den = cross(a, u)
    if abs(den) < 1e-9:
        inf["avisos"].append("el sensor está paralelo al eje de la lente: no se puede ajustar")
    else:
        w = (S[0] - Lc[0], S[1] - Lc[1])
        s_ax = cross(w, u) / den      # distancia lente–sensor a lo largo del eje
        p_ax = cross(w, a) / den      # posición del cruce en la fila, desde el centro del sensor (en −u)
        u_mot = (nrm[0] * -math.sin(psi) + tng[0] * math.cos(psi), nrm[1] * -math.sin(psi) + tng[1] * math.cos(psi))
        sg = 1.0 if dot(u, u_mot) >= 0 else -1.0
        p0 = sensor.get("pixel_eje", 0.5 * (sensor["pixeles"] - 1))
        poner("sensor", "pixel_eje", p0 + sg * p_ax / paso, p0, "px")
        delta = s_ax - f
        b0 = lente.get("desenfoque_px", 1.0)
        poner("lente", "desenfoque_px", math.hypot(b0, abs(delta) * D / (4 * f) / paso), b0, "px")
        if abs(delta) > 1e-3:
            inf["desenfoque_mm"] = round(delta, 4)
        incl = math.degrees(math.asin(max(-1.0, min(1.0, abs(cross(u, u_mot))))))
        if incl > 0.5:
            inf["avisos"].append("el sensor está inclinado %.1f° respecto al plano focal: el motor lo supone perpendicular al eje" % incl)

    # LED: distancia y ángulo de la iluminación desde el punto de entrada nominal.
    P0, e0 = g["led"]["posicion"], g["led"]["eje"]
    Ent = (P0[0] - e0[0] * fuente["distancia_mm"], P0[1] - e0[1] * fuente["distancia_mm"])
    P = mover(dE, P0)
    v = (P[0] - Ent[0], P[1] - Ent[1])
    dist = math.hypot(*v)
    poner("fuente", "distancia_mm", dist, fuente["distancia_mm"], "mm")
    vidrio = ins["prisma"].get("vidrio", "")
    if vidrio in SELLMEIER and dist > 0:
        B, C = SELLMEIER[vidrio]
        l2 = (fuente.get("centro_nm", 589.3) * 1e-3) ** 2
        npr = math.sqrt(1 + sum(bb * l2 / (l2 - cc) for bb, cc in zip(B, C)))
        e = (v[0] / dist, v[1] / dist)
        out = (-e[0], e[1])
        psi_i = math.atan2(dot(out, tng), dot(out, nrm))
        th = math.degrees(b + math.asin(math.sin(psi_i) / npr))
        nominal = fuente.get("centro_angular_deg") or ins["prisma"]["beta_deg"]
        poner("fuente", "centro_angular_deg", th, nominal, "°")
    elif not dE.isIdentity():
        inf["avisos"].append("vidrio «%s» sin Sellmeier en el exportador: no se ajusta el ángulo del LED" % vidrio)
    for c in inf["cambios"]:
        App.Console.PrintMessage("exportar: óptica del CAD — %s\n" % c)
    for w_ in inf["avisos"]:
        App.Console.PrintWarning("exportar: AVISO — %s\n" % w_)
    return ins, inf


def instrumento_del_cad(carpeta_cad, doc=None):
    """«instrumento»: la geometría del motor que usó el CAD, ajustada a la colocación real de la óptica."""
    import glob
    rutas = [os.environ["ORTMK_GEOMETRIA"]] if os.environ.get("ORTMK_GEOMETRIA") else sorted(glob.glob(os.path.join(carpeta_cad, "geometria*.json")))
    for ruta in rutas:
        with open(ruta, encoding="utf-8") as f:
            g = json.load(f)
        if "instrumento" in g:
            App.Console.PrintMessage("exportar: óptica del instrumento de %s\n" % os.path.basename(ruta))
            res = {"instrumento": g["instrumento"], "geometria_desde": os.path.basename(ruta)}
            if doc is not None and all(k in g for k in ("lente", "sensor", "led")):
                res["instrumento"], res["optica_cad"] = optica_del_cad(doc, g["instrumento"], g)
            return res
    App.Console.PrintWarning("exportar: no hay geometria*.json con «instrumento» junto al CAD; el motor no podrá simular el sensor\n")
    return {}


def main():
    doc = App.ActiveDocument if (App.GuiUp and App.ActiveDocument) else App.openDocument(SRC)
    doc.recompute()
    out = {"modelo": doc.Name, "fuente_cad": os.path.basename(doc.FileName or SRC), "unidades": "mm", "piezas": [],
           "solidos3d": []}
    cuerpos = [o for o in doc.Objects if getattr(o, "OrtmkRol", None) in BODIES]
    out["anclajes"] = []
    for o in doc.Objects:
        rol = getattr(o, "OrtmkRol", None)
        if not rol:
            continue
        sh = o.Shape
        out["solidos3d"].append(malla(o))
        if rol not in NO_ANCLAJE and getattr(o, "OrtmkMaterial", "") and sh.Volume > 0:
            a = anclaje(o, cuerpos)
            if a:
                out["anclajes"].append(a)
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
            punta = getattr(o, "OrtmkPunta", None)  # piezas hechas a mano (Part::Feature) no tienen la punta en Placement
            out["termometro"] = {
                "punta": p2(punta if punta is not None else o.Placement.Base),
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
        elif rol == "detector":
            # La línea activa del sensor hace de «pantalla»: píxel 0 en el origen, paso = resolución.
            u = o.Placement.Rotation.multVec(App.Vector(1, 0, 0))
            zl = o.Placement.Rotation.multVec(App.Vector(0, 0, 1))
            n = math.hypot(u.x, u.z)
            org = o.Placement.Base + zl * float(getattr(o, "OrtmkLineaZ_mm", 0.0))
            paso_mm = o.OrtmkPaso_um * 1e-3
            out["pantalla"] = {
                "origen": p2(org), "direccion": [r6(u.x / n), r6(u.z / n)],
                "longitud_mm": r6(o.OrtmkPixeles * paso_mm), "resolucion_mm": r6(paso_mm), "juicio_borde_mm": r6(paso_mm),
            }
            out["detector"] = {
                "modelo": o.OrtmkModelo, "pixeles": o.OrtmkPixeles, "paso_um": o.OrtmkPaso_um, "pozo_e": o.OrtmkPozo_e,
                "ruido_lectura_e": o.OrtmkRuidoLectura_e, "oscuridad_e": o.OrtmkOscuridad_e, "bits_adc": o.OrtmkBitsAdc,
                "fraccion_pico": o.OrtmkFraccionPico, "moteado_contraste": o.OrtmkMoteadoContraste,
                "moteado_grano_px": o.OrtmkMoteadoGrano_px, "lecturas_promediadas": o.OrtmkLecturas,
                "desenfoque_px": o.OrtmkDesenfoque_px, "moteado_variable": bool(getattr(o, "OrtmkMoteadoVariable", True)),
            }
        elif rol == "peltier" and hasattr(o, "OrtmkConsigna_C"):
            out["control"] = {
                "actuador": getattr(o, "OrtmkActuador", "peltier"), "rol": "peltier", "consigna_C": o.OrtmkConsigna_C,
                "p_max_W": o.OrtmkPmax_W, "p_min_W": o.OrtmkPmin_W, "kp_W_K": o.OrtmkKp_W_K, "ki_W_Ks": o.OrtmkKi_W_Ks,
                "kd_Ws_K": o.OrtmkKd_Ws_K, "desfase_prisma_C": o.OrtmkDesfasePrisma_C, "cop": getattr(o, "OrtmkCOP", 0.6),
            }
            if hasattr(o, "OrtmkTecImax_A"):
                out["control"].update({
                    "tec_imax_A": o.OrtmkTecImax_A, "tec_vmax_V": o.OrtmkTecVmax_V, "tec_dtmax_K": o.OrtmkTecDTmax_K,
                    "tec_th_K": o.OrtmkTecTh_K, "v_limite_V": o.OrtmkVLimite_V, "r_driver_ohm": o.OrtmkRDriver_ohm,
                })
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
        if "prior_dispersion" in params:
            out["prior_dispersion"] = params["prior_dispersion"]
    # Los modelos de láser (M1, M2) necesitan láser y pantalla (o sensor); el instrumento de referencia
    # (M3: LED, lente y sensor) se exporta solo para verlo: «tipo»: «instrumento».
    if "laser" in out:
        if "pantalla" not in out:
            raise SystemExit("exportar: falta un objeto con OrtmkRol = «pantalla» o «detector»")
        out["tipo"] = "laser"
    else:
        out["tipo"] = "instrumento"
        # La óptica del instrumento (prisma, LED, lente, sensor) sale del motor: es la misma geometría con la que
        # se construyó el CAD (cad/geometria_*.json, o ORTMK_GEOMETRIA), corregida con la colocación real de la
        # lente, el sensor y el LED en el CAD (optica_del_cad). Con ella el motor simula el sensor.
        out.update(instrumento_del_cad(os.path.dirname(os.path.abspath(doc.FileName or SRC)), doc))
    dst = DST or os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(doc.FileName or SRC))), "diseno.json")
    with open(dst, "w", encoding="utf-8") as f:
        json.dump(out, f, indent=1, ensure_ascii=False)
    App.Console.PrintMessage("exportar: %s → %s (%d piezas, %d sólidos 3D, %d triángulos)\n" % (
        out["fuente_cad"], dst, len(out["piezas"]), len(out["solidos3d"]), sum(len(x["triangulos"]) for x in out["solidos3d"])))


main()
