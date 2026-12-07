"""Blender: une los fotogramas final_*.jpg en un MP4 (H.264) con el editor de video.

blender -b --factory-startup -P codificar.py -- <carpeta de fotogramas> <salida.mp4> <fps>
"""
import glob
import os
import sys

import bpy

args = sys.argv[sys.argv.index("--") + 1:]
CARPETA, SALIDA, FPS = args[0], args[1], int(args[2])
fotos = sorted(glob.glob(os.path.join(CARPETA, "final_*.jpg")))
if not fotos:
    sys.exit("no hay fotogramas")

bpy.ops.wm.read_factory_settings(use_empty=True)
esc = bpy.context.scene
ed = esc.sequence_editor_create()
strips = ed.strips if hasattr(ed, "strips") else ed.sequences
tira = strips.new_image("video", fotos[0], channel=1, frame_start=1)
for f in fotos[1:]:
    tira.elements.append(os.path.basename(f))

from PIL import Image  # noqa: E402  (Blender trae PIL? si no, se lee el tamaño con bpy)
try:
    ancho, alto = Image.open(fotos[0]).size
except Exception:
    img = bpy.data.images.load(fotos[0])
    ancho, alto = img.size

r = esc.render
r.resolution_x, r.resolution_y, r.resolution_percentage = ancho, alto, 100
r.fps = FPS
esc.frame_start, esc.frame_end = 1, len(fotos)
r.image_settings.media_type = "VIDEO" if hasattr(r.image_settings, "media_type") else r.image_settings.file_format
r.image_settings.file_format = "FFMPEG"
r.ffmpeg.format = "MPEG4"
r.ffmpeg.codec = "H264"
r.ffmpeg.constant_rate_factor = "HIGH"
r.ffmpeg.ffmpeg_preset = "GOOD"
r.ffmpeg.gopsize = FPS
r.ffmpeg.audio_codec = "NONE"
esc.view_settings.view_transform = "Standard"
r.filepath = SALIDA
r.use_file_extension = False
bpy.ops.render.render(animation=True)
print("CODIFICAR_OK", SALIDA, len(fotos))
