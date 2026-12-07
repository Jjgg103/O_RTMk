# O_RTMk — utilidades comunes para los CAD de los modelos (FreeCAD 1.x).
#
#   import sys; sys.path.insert(0, "<raíz>/modelos/comun"); from cad_comun import *
#
# Cada pieza lleva las propiedades que lee modelos/comun/exportar_diseno.py: OrtmkRol (papel),
# OrtmkMaterial, OrtmkGrupo (componente al que pertenece), OrtmkColor, OrtmkAlfa y OrtmkDescripcion.

import math

import FreeCAD as App
import Part

C_PCB_NEGRA, C_PCB_AZUL, C_PCB_MORADA, C_PCB_VERDE, C_BAQUELITA = "#1b1f24", "#2a6db5", "#5b2c83", "#1f7a4a", "#c9a46a"
C_METAL, C_NEGRO, C_BORNA, C_LATON, C_ALU, C_ANODIZADO = "#c9ccd1", "#141414", "#2f7fd0", "#b08d57", "#c3c9d2", "#2e3238"


def prop(obj, kind, name, value, doc="O_RTMk"):
    obj.addProperty(kind, name, "O_RTMk", doc)
    setattr(obj, name, value)


def tag(obj, rol, material="", descripcion="", grupo="", color="#cccccc", alfa=1.0):
    prop(obj, "App::PropertyString", "OrtmkRol", rol, "papel de la pieza para el motor")
    prop(obj, "App::PropertyString", "OrtmkMaterial", material, "material (catálogo del motor)")
    prop(obj, "App::PropertyString", "OrtmkGrupo", grupo or obj.Label, "componente al que pertenece")
    prop(obj, "App::PropertyString", "OrtmkColor", color, "color para la interfaz")
    prop(obj, "App::PropertyFloat", "OrtmkAlfa", alfa, "opacidad (0–1) para la interfaz")
    prop(obj, "App::PropertyString", "OrtmkDescripcion", descripcion, "qué es y cómo se fabrica")


def solido(doc, nombre, shape, grupo, desc, color, rol="electronica", material="FR4", alfa=1.0):
    ob = doc.addObject("Part::Feature", nombre)
    ob.Shape = shape
    tag(ob, rol, material, desc, grupo=grupo, color=color, alfa=alfa)
    return ob


def V(*a):
    return App.Vector(*a)


def caja(x, y, z, lx, ly, lz):
    return Part.makeBox(lx, ly, lz, V(x, y, z))


def cilindro(r, h, base, eje):
    return Part.makeCylinder(r, h, V(*base), V(*eje))


def rot_y_for(u):
    """Rotación alrededor de Y que lleva el eje X local a la dirección 2D u = (ux, uz)."""
    return App.Rotation(V(0, 1, 0), math.degrees(math.atan2(-u[1], u[0])))


def caja_orientada(origen, u, a0, largo, y0, ancho, n0, grosor):
    """Caja alineada con la dirección 2D u (plano XZ): de a0 a a0+largo a lo largo de u, de y0 a y0+ancho
    en Y y de n0 a n0+grosor en la normal n = (−u_z, u_x) (90° a la izquierda de u)."""
    sh = Part.makeBox(largo, ancho, grosor)
    rot = rot_y_for(u)
    zl = rot.multVec(V(0, 0, 1))
    base = V(origen[0] + u[0] * a0, y0, origen[1] + u[1] * a0)
    n = (-u[1], u[0])
    s = 1.0 if zl.x * n[0] + zl.z * n[1] > 0 else -1.0
    base = base + zl * (s * n0) - (zl * grosor if s < 0 else V(0, 0, 0))
    sh.Placement = App.Placement(base, rot)
    return sh


def tubo(pts, r):
    """Cable: un cilindro por tramo (sin esferas en los codos: a esta escala no se ven y multiplican la malla)."""
    piezas = []
    for a, b in zip(pts, pts[1:]):
        va, vb = V(*a), V(*b)
        dv = vb - va
        if dv.Length > 1e-6:
            piezas.append(Part.makeCylinder(r, dv.Length, va, dv))
    return Part.makeCompound(piezas)


class Placa:
    """PCB paralela a un panel vertical (plano XZ en y = yp, piezas hacia +y): esquina inferior izquierda
    (x0, z0), tamaño w × h, a «s» mm del panel sobre cuatro separadores de latón."""

    def __init__(self, doc, yp, grupo, x0, z0, w, h, s, color, desc, grosor=1.6):
        self.doc, self.grupo, self.x0, self.z0, self.w, self.h = doc, grupo, x0, z0, w, h
        self.y0 = yp + s
        self.top = self.y0 + grosor
        solido(doc, grupo + "_PCB", caja(x0, self.y0, z0, w, grosor, h), grupo, desc, color)
        seps = [cilindro(1.6, s, (x0 + dx, yp, z0 + dz), (0, 1, 0)) for dx in (2.5, w - 2.5) for dz in (2.5, h - 2.5)]
        solido(doc, grupo + "_Separadores", seps[0].multiFuse(seps[1:]), grupo,
               "Separadores de latón M3 de %.0f mm: separan la placa del panel" % s, C_LATON, material="")

    def pieza(self, nombre, u, v, lu, lv, alto, color, desc, base=None, forma=None):
        y = self.top if base is None else base
        sh = forma if forma is not None else caja(self.x0 + u, y, self.z0 + v, lu, alto, lv)
        return solido(self.doc, self.grupo + "_" + nombre, sh, self.grupo, desc, color)

    def p(self, u, v, alto=0.0):
        return (self.x0 + u, self.top + alto, self.z0 + v)


def fallo(msg):
    App.Console.PrintError(msg + "\n")
    print(msg, flush=True)
    raise SystemExit(msg)


def comprobar(doc, nombre_modelo):
    """Piezas válidas y sin solapes; los cables pueden tocar placas y otros cables."""
    bad = [ob.Name for ob in doc.Objects if hasattr(ob, "Shape") and ob.TypeId.startswith("Part::") and (ob.Shape.isNull() or not ob.Shape.isValid())]
    if bad:
        fallo("%s: piezas no válidas: %s" % (nombre_modelo, bad))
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
                fallo("%s: %s y %s se solapan (%.3f mm³)" % (nombre_modelo, a.Label, b.Label, v))
    return roles


def colorear(doc):
    if not App.GuiUp:
        return
    for ob in doc.Objects:
        if getattr(ob, "OrtmkColor", "") and ob.ViewObject:
            hx = ob.OrtmkColor.lstrip("#")
            ob.ViewObject.ShapeColor = tuple(int(hx[i:i + 2], 16) / 255.0 for i in (0, 2, 4))
            ob.ViewObject.Transparency = int(round(100 * (1 - ob.OrtmkAlfa)))


def guardar(doc, roles, out, nombre_modelo):
    import os
    # Colocación con la que se construyó cada pieza: si luego se mueve en FreeCAD, el exportador ve la
    # diferencia (Placement · nominal⁻¹) y la lleva al motor (óptica del instrumento, exportar_diseno.py).
    for ob in roles:
        if not hasattr(ob, "OrtmkColocacionNominal"):
            ob.addProperty("App::PropertyPlacement", "OrtmkColocacionNominal", "O_RTMk", "colocación con la que se construyó la pieza")
        ob.OrtmkColocacionNominal = ob.Placement
    doc.saveAs(out)
    if App.GuiUp:
        import ImportGui
        ImportGui.export(roles, os.path.splitext(out)[0] + ".step")
    else:
        import Import
        Import.export(roles, os.path.splitext(out)[0] + ".step")
    App.Console.PrintMessage("%s: CAD guardado en %s (+ .step), %d piezas sin interferencias\n" % (nombre_modelo, out, len(roles)))
    print("%s: CAD guardado en %s (+ .step), %d piezas sin interferencias" % (nombre_modelo, out, len(roles)), flush=True)
