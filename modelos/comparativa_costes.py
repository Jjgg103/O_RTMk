#!/usr/bin/env python3
# O_RTMk — comparativa de coste y prestaciones de los modelos (M1, M2, M3).
#
#   python3 modelos/comparativa_costes.py            → tabla en la consola + comparativa_costes.json
#   python3 modelos/comparativa_costes.py --md       → además, comparativa_costes.md
#   python3 modelos/comparativa_costes.py --csv      → además, comparativa/*.csv (los datos del panel publicado)
#
# Lee modelos/*/costes.json. Cada partida tiene precio mínimo y máximo por unidad (EUR, IVA incluido,
# sin envío) y cantidad; las marcadas con «solo_variante» solo cuentan en esa variante del modelo.
# El «típico» es la media de mínimo y máximo.

import csv
import glob
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(HERE, "tipo_cambio.json"), encoding="utf-8") as _f:
    CAMBIO = json.load(_f)
COP = CAMBIO["EUR_COP"]


def cop(eur):
    """Pesos colombianos redondeados a miles."""
    return int(round(eur * COP, -3))


def fmt_cop(x):
    return "{:,}".format(x).replace(",", ".")


def totals(model, variant=None):
    lo = hi = 0.0
    groups = {}
    for p in model["partidas"]:
        v = p.get("solo_variante")
        if v and v != variant:
            continue
        a, b = p["cantidad"] * p["precio_min"], p["cantidad"] * p["precio_max"]
        lo += a
        hi += b
        g = groups.setdefault(p["grupo"], [0.0, 0.0])
        g[0] += a
        g[1] += b
    return lo, hi, groups


def main():
    rows, items, sens = [], [], []
    for path in sorted(glob.glob(os.path.join(HERE, "M*_*", "costes.json"))):
        with open(path, encoding="utf-8") as f:
            m = json.load(f)
        for p in m["partidas"]:
            items.append({"modelo": m["nombre"], "grupo": p["grupo"], "pieza": p["pieza"], "especificacion": p["especificacion"],
                          "cantidad": p["cantidad"], "precio_min": p["precio_min"], "precio_max": p["precio_max"],
                          "subtotal_min": p["cantidad"] * p["precio_min"], "subtotal_max": p["cantidad"] * p["precio_max"],
                          "subtotal_min_cop": cop(p["cantidad"] * p["precio_min"]), "subtotal_max_cop": cop(p["cantidad"] * p["precio_max"]),
                          "solo_variante": p.get("solo_variante", ""), "proveedor": p["proveedor"]})
        for c in m.get("sensibilidad", {}).get("casos", []):
            sens.append(dict(c, modelo=m["nombre"]))
        variants = m.get("variantes") or {None: {"nombre": m["nombre"], "U_brix_k2": m["prestaciones"]["U_brix_k2"]}}
        for key, v in variants.items():
            lo, hi, groups = totals(m, key)
            rows.append({
                "modelo": m["modelo"], "variante": key, "nombre": v["nombre"], "resumen": m["resumen"],
                "coste_min": round(lo), "coste_max": round(hi), "coste_tipico": round((lo + hi) / 2),
                "coste_min_cop": cop(lo), "coste_max_cop": cop(hi), "coste_tipico_cop": cop((lo + hi) / 2),
                "U_brix_k2": v["U_brix_k2"], "nota": v.get("nota", ""),
                "rango_brix": m["prestaciones"]["rango_brix"], "dominante": m["prestaciones"]["dominante"],
                "horas_montaje": m.get("horas_montaje"),
                "grupos": {g: [round(a, 1), round(b, 1)] for g, (a, b) in groups.items()},
            })
    out = os.path.join(HERE, "comparativa_costes.json")
    with open(out, "w", encoding="utf-8") as f:
        json.dump({"fecha_precios": "2026-12", "moneda": "EUR", "tipo_cambio": CAMBIO, "modelos": rows}, f, indent=1, ensure_ascii=False)

    lines = ["| Modelo | Coste (€) | Típico (€) | Coste (COP) | Típico (COP) | U(k=2) °Bx | Montaje (h) |", "|---|---|---|---|---|---|---|"]
    for r in rows:
        h = r["horas_montaje"]
        lines.append("| %s | %d–%d | %d | %s–%s | %s | ±%.2f | %s |" % (
            r["nombre"], r["coste_min"], r["coste_max"], r["coste_tipico"], fmt_cop(r["coste_min_cop"]), fmt_cop(r["coste_max_cop"]),
            fmt_cop(r["coste_tipico_cop"]), r["U_brix_k2"],
            "%d–%d" % tuple(h) if h else "—"))
    table = "\n".join(lines)
    print(table)
    if "--md" in sys.argv:
        with open(os.path.join(HERE, "comparativa_costes.md"), "w", encoding="utf-8") as f:
            f.write("# O_RTMk — coste y prestaciones por modelo\n\nPrecios de 2026-12, EUR con IVA y sin envío. "
                    "Generado por `modelos/comparativa_costes.py` a partir de `modelos/*/costes.json`.\n\n"
                    "Pesos colombianos: conversión directa a %s COP/€ (%s, `modelos/tipo_cambio.json`). Comprando en Colombia, "
                    "el envío, el arancel y el IVA del 19 %% pueden cambiar bastante la cifra.\n\n" % (fmt_cop(COP), CAMBIO["fecha"]) + table + "\n")
    if "--csv" in sys.argv:
        d = os.path.join(HERE, "comparativa")
        os.makedirs(d, exist_ok=True)
        flat = [{k: v for k, v in r.items() if k not in ("grupos", "rango_brix", "horas_montaje", "resumen")}
                | {"brix_max": r["rango_brix"][1], "horas_min": r["horas_montaje"][0], "horas_max": r["horas_montaje"][1]} for r in rows]
        for name, data in (("modelos", flat), ("partidas", items), ("sensibilidad_m2", sens)):
            with open(os.path.join(d, name + ".csv"), "w", encoding="utf-8", newline="") as f:
                w = csv.DictWriter(f, fieldnames=list(data[0].keys()))
                w.writeheader()
                w.writerows(data)
    print("\n→ %s" % out)


main()
