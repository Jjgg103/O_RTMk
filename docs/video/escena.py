"""Blender: construye la escena de un modelo y renderiza un tramo de fotogramas.

blender -b --factory-startup -P escena.py -- <carpeta del modelo> <carpeta de salida> <desde> <hasta> [muestras] [escala %]

Escribe <salida>/raw_00000.jpg … y <salida>/ancla_<desde>.json con la posición en pantalla del punto de
anclaje de la flecha en cada fotograma (la usa componer.py).
"""
import json
import math
import os
import sys

import bpy
from bpy_extras.object_utils import world_to_camera_view
from mathutils import Euler, Matrix, Quaternion, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import plan as P  # noqa: E402

args = sys.argv[sys.argv.index("--") + 1:]
CARPETA, SALIDA = args[0], args[1]
DESDE, HASTA = int(args[2]), int(args[3])
MUESTRAS = int(args[4]) if len(args) > 4 else 32
ESCALA = int(args[5]) if len(args) > 5 else 100
os.makedirs(SALIDA, exist_ok=True)

plan = P.Plan(CARPETA)
bpy.ops.wm.read_factory_settings(use_empty=True)
esc = bpy.context.scene


def lineal(h):
    c = int(h[1:3], 16) / 255, int(h[3:5], 16) / 255, int(h[5:7], 16) / 255
    return [x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c]


# ---------------------------------------------------------------- mundo, luces, render
mundo = bpy.data.worlds.new("fondo")
esc.world = mundo
mundo.use_nodes = True
mundo.node_tree.nodes["Background"].inputs[0].default_value = (0.021, 0.021, 0.023, 1)  # gris oscuro
mundo.node_tree.nodes["Background"].inputs[1].default_value = 1.0
# la luz del fondo también ilumina un poco (las piezas negras no se pierden contra él)

for nombre, energia, color, rot in (("arriba", 4.2, (1.0, 0.97, 0.92), (math.radians(18), math.radians(-12), 0)),
                                    ("abajo", 2.6, (0.82, 0.88, 1.0), (math.radians(180 - 22), math.radians(10), 0))):
    luz = bpy.data.lights.new(nombre, "SUN")
    luz.energy, luz.color, luz.angle = energia, color, math.radians(12)
    ob = bpy.data.objects.new(nombre, luz)
    ob.rotation_euler = rot
    esc.collection.objects.link(ob)

esc.render.engine = "BLENDER_EEVEE"
esc.eevee.taa_render_samples = MUESTRAS
esc.render.resolution_x, esc.render.resolution_y = P.ANCHO, P.ALTO
esc.render.resolution_percentage = ESCALA
esc.render.image_settings.file_format = "JPEG"
esc.render.image_settings.quality = 95
esc.view_settings.view_transform = "Standard"
esc.view_settings.look = "None"
esc.view_settings.exposure = 0.35
esc.render.fps = P.FPS

# ---------------------------------------------------------------- piezas
sistema = bpy.data.objects.new("Sistema", None)
esc.collection.objects.link(sistema)
nodos_alfa = {}   # índice de grupo → [(nodo Principled, alfa base)]
objetos = {}      # índice de sólido → objeto
vacios = []

for gi, g in enumerate(plan.grupos):
    vac = bpy.data.objects.new("G_" + g["clave"], None)
    vac.parent = sistema
    esc.collection.objects.link(vac)
    vacios.append(vac)
    nodos_alfa[gi] = []
    for i in g["solidos"]:
        s = plan.solidos[i]
        cx, cy, cz = g["centro"]
        verts = [(v[0] - cx, v[1] - cy, v[2] - cz) for v in s["vertices"]]
        me = bpy.data.meshes.new(s["nombre"])
        me.from_pydata(verts, [], [tuple(t) for t in s["triangulos"]])
        me.validate()
        me.shade_smooth()
        me.set_sharp_from_angle(angle=math.radians(32))
        mat = bpy.data.materials.new(s["nombre"])
        mat.use_nodes = True
        bsdf = mat.node_tree.nodes["Principled BSDF"]
        bsdf.inputs["Base Color"].default_value = (*lineal(s.get("color", "#b0b0b0")), 1)
        m = s.get("material", "")
        metal = m in ("aluminio", "acero_inox", "cobre_dorado")
        vidrio = m in ("N-BK7", "N-SF11", "zafiro")
        bsdf.inputs["Metallic"].default_value = 0.35 if metal else 0.0
        bsdf.inputs["Roughness"].default_value = 0.12 if vidrio else (0.38 if metal else 0.55)
        alfa = float(s.get("alfa", 1.0) or 1.0)
        bsdf.inputs["Alpha"].default_value = alfa
        mat.surface_render_method = "BLENDED"
        mat.use_transparency_overlap = True
        nodos_alfa[gi].append((bsdf, alfa))
        me.materials.append(mat)
        ob = bpy.data.objects.new(s["nombre"], me)
        ob.parent = vac
        esc.collection.objects.link(ob)
        objetos[i] = ob

cam_d = bpy.data.cameras.new("cam")
cam_d.lens, cam_d.sensor_width, cam_d.sensor_fit = P.LENTE_MM, P.SENSOR_MM, "HORIZONTAL"
cam_d.clip_start, cam_d.clip_end = 1.0, plan.radio * 40
cam = bpy.data.objects.new("cam", cam_d)
esc.collection.objects.link(cam)
esc.camera = cam


def colocar(t):
    sistema.rotation_euler = (0, 0, plan.angulo_sistema(t))
    e = plan.explosion(t)
    for gi, g in enumerate(plan.grupos):
        vac = vacios[gi]
        vac.location = Vector(g["centro"]) - Vector(plan.centro) + e * Vector(g["desplazamiento"])
        vac.rotation_mode = "QUATERNION"
        vac.rotation_quaternion = Quaternion(Vector(g["eje"]), plan.angulo_pieza(g, t))
        for i in g["solidos"]:
            objetos[i].location = e * Vector(g["abre"][i])
        a = plan.alfa(g, t)
        for bsdf, base in nodos_alfa[gi]:
            bsdf.inputs["Alpha"].default_value = base * a
    pos, obj, despl = plan.posicion_camara(t)
    cam.location = pos
    cam.rotation_mode = "QUATERNION"
    cam.rotation_quaternion = (Vector(obj) - Vector(pos)).to_track_quat("-Z", "Y")
    cam_d.shift_x = despl


anclas = {}
for f in range(DESDE, HASTA):
    t = f / P.FPS
    colocar(t)
    bpy.context.view_layer.update()
    et = plan.etiqueta(t)
    if et is not None:
        g = et[0]
        i, v = g["ancla"]
        ob = objetos[i]
        w = ob.matrix_world @ (Vector(v) - Vector(g["centro"]))
        p = world_to_camera_view(esc, cam, w)
        anclas[f] = [p.x * P.ANCHO, (1 - p.y) * P.ALTO, p.z > 0]
    esc.render.filepath = os.path.join(SALIDA, f"raw_{f:05d}.jpg")
    bpy.ops.render.render(write_still=True)

json.dump(anclas, open(os.path.join(SALIDA, f"ancla_{DESDE:05d}.json"), "w"))
print("ESCENA_OK", DESDE, HASTA)
