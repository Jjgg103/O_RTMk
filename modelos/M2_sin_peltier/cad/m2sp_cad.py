# O_RTMk — Modelo M2 sin Peltier: construye el CAD paramétrico en FreeCAD.
#
# Autor: Juan José García Gil. Desarrollado con la ayuda de Claude (Anthropic).
#
#   freecad modelos/M2_sin_peltier/cad/m2sp_cad.py       (con colores y STEP en color; se cierra solo)
#   ORTMK_FCSTD=modelos/M2_sin_peltier/cad/M2_sin_peltier.FCStd freecadcmd modelos/comun/exportar_diseno.py
#
# Es el CAD del M2 (../../M2_intermedio/cad/m2_cad.py) con los parámetros de esta carpeta, que llevan
# «con_peltier»: false, y la electrónica de este modelo (../electronica.json): sin Peltier, disipador,
# ventilador, puente H, entrada de 12 V, regulador ni deflector. Así los dos modelos comparten la óptica,
# la placa, las mejillas, el sensor y las placas comunes, y un cambio en el M2 llega también a este.

import os

try:
    HERE = os.path.dirname(os.path.abspath(__file__))
except NameError:
    import FreeCAD as App
    HERE = App.getUserMacroDir(True)

os.environ.setdefault("ORTMK_PARAMETROS", os.path.join(HERE, "parametros_m2_sin_peltier.json"))
os.environ.setdefault("ORTMK_ELECTRONICA", os.path.join(HERE, "..", "electronica.json"))
os.environ.setdefault("ORTMK_FCSTD", os.path.join(HERE, "M2_sin_peltier.FCStd"))

_base = os.path.join(HERE, "..", "..", "M2_intermedio", "cad", "m2_cad.py")
with open(_base, encoding="utf-8") as _f:
    _codigo = compile(_f.read(), _base, "exec")
exec(_codigo, {"__name__": "__main__", "__file__": _base})
