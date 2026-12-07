"""Genera el video de vista explosionada de uno o varios modelos.

python3 docs/video/generar.py [modelos...] [--salida DIR] [--trabajo DIR] [--procesos N] [--muestras N] [--conservar]

Sin modelos, hace los cinco. Por modelo: Blender renderiza los fotogramas en tramos (varios procesos a la vez),
componer.py dibuja las etiquetas y codificar.py hace el MP4. Se puede interrumpir y relanzar: los tramos ya
renderizados no se repiten. Los fotogramas se borran al terminar cada video (salvo con --conservar).
"""
import argparse
import glob
import os
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

AQUI = os.path.dirname(os.path.abspath(__file__))
RAIZ = os.path.abspath(os.path.join(AQUI, "..", ".."))
sys.path.insert(0, AQUI)
import plan as P  # noqa: E402

TRAMO = 120


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


def blender(script, *args):
    r = subprocess.run(["blender", "-b", "--factory-startup", "-P", os.path.join(AQUI, script), "--", *map(str, args)],
                       capture_output=True, text=True)
    if r.returncode != 0 or ("_OK" not in r.stdout):
        raise RuntimeError(f"{script} {args}: {r.stdout[-1500:]}\n{r.stderr[-1500:]}")
    return r.stdout


def un_modelo(modelo, salida, trabajo, procesos, muestras, conservar):
    carpeta = os.path.join(RAIZ, "modelos", modelo)
    plan = P.Plan(carpeta)
    tmp = os.path.join(trabajo, modelo)
    os.makedirs(tmp, exist_ok=True)
    n = plan.fotogramas
    tramos = [(a, min(n, a + TRAMO)) for a in range(0, n, TRAMO)]
    pend = [(a, b) for a, b in tramos
            if not (os.path.exists(os.path.join(tmp, f"ancla_{a:05d}.json"))
                    and all(os.path.exists(os.path.join(tmp, f"raw_{f:05d}.jpg")) for f in range(a, b)))]
    log(f"{modelo}: {plan.nombre}, {len(plan.recorrido)} piezas, {plan.duracion:.0f} s, {n} fotogramas; "
        f"faltan {len(pend)} de {len(tramos)} tramos")
    t0, hechos = time.time(), [0]

    def tramo(ab):
        blender("escena.py", carpeta, tmp, ab[0], ab[1], muestras)
        hechos[0] += 1
        v = (time.time() - t0) / hechos[0]
        log(f"  {modelo}: tramo {ab[0]}–{ab[1]} listo ({hechos[0]}/{len(pend)}; quedan ~{v * (len(pend) - hechos[0]) / procesos / 60:.0f} min)")

    with ThreadPoolExecutor(procesos) as ex:
        list(ex.map(tramo, pend))
    log(f"  {modelo}: etiquetas")
    r = subprocess.run([sys.executable, os.path.join(AQUI, "componer.py"), carpeta, tmp], capture_output=True, text=True)
    if "COMPONER_OK" not in r.stdout:
        raise RuntimeError(r.stderr[-2000:])
    os.makedirs(salida, exist_ok=True)
    mp4 = os.path.join(salida, f"{modelo}.mp4")
    log(f"  {modelo}: codificando")
    blender("codificar.py", tmp, mp4, P.FPS)
    log(f"{modelo}: listo → {mp4} ({os.path.getsize(mp4) / 1e6:.1f} MB, {time.time() - t0:.0f} s)")
    if not conservar:
        shutil.rmtree(tmp)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("modelos", nargs="*")
    ap.add_argument("--salida", default=os.path.join(os.path.dirname(RAIZ), "O_RTMk_videos"))
    ap.add_argument("--trabajo", default=os.path.join(os.path.dirname(RAIZ), ".videos_tmp"))
    ap.add_argument("--procesos", type=int, default=3)
    ap.add_argument("--muestras", type=int, default=16)
    ap.add_argument("--conservar", action="store_true")
    a = ap.parse_args()
    modelos = a.modelos or sorted(os.path.basename(os.path.dirname(p))
                                  for p in glob.glob(os.path.join(RAIZ, "modelos", "*", "diseno.json")))
    for m in modelos:
        un_modelo(m, a.salida, a.trabajo, a.procesos, a.muestras, a.conservar)
    log("TODO_OK")


if __name__ == "__main__":
    main()
