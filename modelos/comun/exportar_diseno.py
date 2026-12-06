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


def area_poligono(p):
    return abs(sum(p[i - 1][0] * p[i][1] - p[i][0] * p[i - 1][1] for i in range(len(p)))) / 2


def instrumento_del_cad(carpeta_cad):
    """«instrumento»: la geometría del motor que usó el CAD."""
    import glob
    rutas = [os.environ["ORTMK_GEOMETRIA"]] if os.environ.get("ORTMK_GEOMETRIA") else sorted(glob.glob(os.path.join(carpeta_cad, "geometria*.json")))
    for ruta in rutas:
        with open(ruta, encoding="utf-8") as f:
            g = json.load(f)
        if "instrumento" in g:
            App.Console.PrintMessage("exportar: óptica del instrumento de %s\n" % os.path.basename(ruta))
            return {"instrumento": g["instrumento"], "geometria_desde": os.path.basename(ruta)}
    App.Console.PrintWarning("exportar: no hay geometria*.json con «instrumento» junto al CAD; el motor no podrá simular el sensor\n")
    return {}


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
        # se construyó el CAD (cad/geometria_*.json, o ORTMK_GEOMETRIA). Con ella el motor simula el sensor.
        out.update(instrumento_del_cad(os.path.dirname(os.path.abspath(doc.FileName or SRC))))
    dst = DST or os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(doc.FileName or SRC))), "diseno.json")
    with open(dst, "w", encoding="utf-8") as f:
        json.dump(out, f, indent=1, ensure_ascii=False)
    App.Console.PrintMessage("exportar: %s → %s (%d piezas, %d sólidos 3D, %d triángulos)\n" % (
        out["fuente_cad"], dst, len(out["piezas"]), len(out["solidos3d"]), sum(len(x["triangulos"]) for x in out["solidos3d"])))


main()
