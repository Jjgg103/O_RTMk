"""Convierte montaje.json en docs/montaje_m1.tex (incluido por m1_minimo.tex), para que la guía de la
interfaz y la del documento sean la misma.

    python3 modelos/M1_minimo/docs/generar_montaje_tex.py
"""
import json
import os

HERE = os.path.dirname(os.path.abspath(__file__))
g = json.load(open(os.path.join(HERE, "..", "montaje.json"), encoding="utf-8"))


def tex(s):
    rep = {"\\": r"\textbackslash{}", "&": r"\&", "%": r"\%", "$": r"\$", "#": r"\#", "_": r"\_",
           "{": r"\{", "}": r"\}", "~": r"\textasciitilde{}", "^": r"\^{}", "Ø": r"\O{}",
           "±": r"$\pm$", "×": r"$\times$", "≈": r"$\approx$", "→": r"$\rightarrow$", "°": r"\textdegree{}",
           "≥": r"$\geq$", "≤": r"$\leq$", "−": "--", "·": r"$\cdot$"}
    return "".join(rep.get(c, c) for c in s)


out = [r"\section{Montaje paso a paso}", "",
       tex(g["resumen"]), "", r"\textbf{Tiempo:} " + tex(g["tiempo"]) + ".", "",
       r"\begin{figure}[H]", r"  \centering",
       r"  \includegraphics[width=0.49\textwidth]{m1_3d_conjunto.pdf}\hfill",
       r"  \includegraphics[width=0.49\textwidth]{m1_3d_despiece.pdf}",
       r"  \caption{El conjunto montado y el despiece del núcleo, dibujados desde la malla del CAD con sus "
       r"colores: prisma azul claro translúcido, muestra azul, placa de aluminio gris, sonda gris oscuro, "
       r"varilla verde agua, láser rojo, tacos y panel de madera, pantalla blanca.}",
       r"  \label{fig:3d}", r"\end{figure}", "",
       r"\subsection{Herramientas, consumibles y plantillas}", "",
       r"\begin{description}",
       r"  \item[Herramientas.] " + "; ".join(tex(h) for h in g["herramientas"]) + ".",
       r"  \item[Consumibles.] " + "; ".join(tex(h) for h in g["consumibles"]) + ".",
       r"  \item[Plantillas.] " + tex(g["plantillas"]),
       r"\end{description}", "",
       r"\subsection{Pasos}", "",
       "La misma guía aparece en la pestaña \\emph{Montaje} de la interfaz, con las piezas de cada "
       "paso resaltadas en la vista 3D.", ""]
for p in g["pasos"]:
    out += [r"\paragraph{" + tex(p["titulo"]) + "}", tex(p["texto"]), "",
            r"\noindent\emph{Comprobación:} " + tex(p["comprobacion"])]
    if p.get("precaucion"):
        out += ["", r"\noindent\emph{Precaución:} " + tex(p["precaucion"])]
    out += [""]
open(os.path.join(HERE, "montaje_m1.tex"), "w", encoding="utf-8").write("\n".join(out))
print("montaje_m1.tex:", len(g["pasos"]), "pasos")
