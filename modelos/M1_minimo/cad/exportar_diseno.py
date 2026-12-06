# O_RTMk — exporta el M1 de FreeCAD a modelos/M1_minimo/diseno.json.
#
#   freecadcmd modelos/M1_minimo/cad/exportar_diseno.py
#
# El exportador es común a todos los modelos (modelos/comun/exportar_diseno.py); este archivo solo
# lo llama con el CAD del M1 por defecto.

import os
import runpy

import FreeCAD as App

try:
    HERE = os.path.dirname(os.path.abspath(__file__))
except NameError:
    HERE = App.getUserMacroDir(True)
os.environ.setdefault("ORTMK_FCSTD", os.path.join(HERE, "M1_minimo.FCStd"))
runpy.run_path(os.path.join(HERE, "..", "..", "comun", "exportar_diseno.py"), run_name="__main__")
