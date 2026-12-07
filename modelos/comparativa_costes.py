#!/usr/bin/env python3
# O_RTMk — comparativa de coste y prestaciones de los modelos (M1, M2, M3 y M3 ultra).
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


with open(os.path.join(HERE, "importacion_colombia.json"), encoding="utf-8") as _f:
    IMP = json.load(_f)


def pedido_de(p):
    """Pedido internacional al que va la partida, o None si se compra en Colombia."""
    if "origen" in p:
        return None if p["origen"] == "local" else p["origen"]
    prov = p.get("proveedor", "")
    if any(prov.startswith(x) for x in IMP["local_si_empieza_por"]):
        return None
    for nombre in IMP["pedidos"]["orden"]:
        if any(k in prov for k in IMP["pedidos"][nombre]["claves"]):
            return nombre
    return None


def colombia(model, variant=None):
    """Coste (mín, máx) en COP comprando desde Colombia: lo importado, sin IVA europeo, con el envío de su origen,
    arancel si el pedido pasa del umbral e IVA del 19 % si pasa del umbral de su origen (200 USD desde EE. UU.,
    0 desde China o la UE); lo local, al precio convertido."""
    usd = IMP["EUR_USD"]
    res = []
    for extremo in ("min", "max"):
        local, pedidos = 0.0, {}
        for p in model["partidas"]:
            v = p.get("solo_variante")
            if v and v != variant:
                continue
            eur = p["cantidad"] * p["precio_" + extremo]
            ped = pedido_de(p)
            if ped is None:
                local += eur
            else:
                pedidos[ped] = pedidos.get(ped, 0.0) + eur / (1 + IMP["iva_europeo"])
        total = local
        for ped, neto in pedidos.items():
            org = IMP["origenes"][IMP["pedidos"][ped]["origen"]]
            envio = org["envio_usd_" + extremo] / usd
            base = neto + envio
            arancel = IMP["arancel_" + extremo] * base if base * usd > IMP["umbral_arancel_usd"] else 0.0
            iva = IMP["iva_colombia"] * (base + arancel) if base * usd > org["umbral_iva_usd"] else 0.0
            total += base + arancel + iva
        res.append((total, len(pedidos)))
    return cop(res[0][0]), cop(res[1][0]), res[1][1]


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
            clo, chi, npedidos = colombia(m, key)
            rows.append({
                "modelo": m["modelo"], "variante": key, "nombre": v["nombre"], "resumen": m["resumen"],
                "coste_min": round(lo), "coste_max": round(hi), "coste_tipico": round((lo + hi) / 2),
                "coste_min_cop": cop(lo), "coste_max_cop": cop(hi), "coste_tipico_cop": cop((lo + hi) / 2),
                "colombia_min_cop": clo, "colombia_max_cop": chi, "colombia_tipico_cop": int(round((clo + chi) / 2, -3)),
                "pedidos_importados": npedidos,
                "U_brix_k2": v["U_brix_k2"], "nota": v.get("nota", ""),
                "rango_brix": m["prestaciones"]["rango_brix"], "dominante": m["prestaciones"]["dominante"],
                "horas_montaje": m.get("horas_montaje"),
                "grupos": {g: [round(a, 1), round(b, 1)] for g, (a, b) in groups.items()},
            })
    out = os.path.join(HERE, "comparativa_costes.json")
    with open(out, "w", encoding="utf-8") as f:
        json.dump({"fecha_precios": "2026-12", "moneda": "EUR", "tipo_cambio": CAMBIO, "importacion_colombia": IMP, "modelos": rows}, f, indent=1, ensure_ascii=False)

    lines = ["| Modelo | Coste (€) | Típico (€) | Coste (COP) | Típico (COP) | Comprando desde Colombia (COP) | U(k=2) °Bx | Montaje (h) |",
             "|---|---|---|---|---|---|---|---|"]
    for r in rows:
        h = r["horas_montaje"]
        lines.append("| %s | %d–%d | %d | %s–%s | %s | %s–%s | ±%s | %s |" % (
            r["nombre"], r["coste_min"], r["coste_max"], r["coste_tipico"], fmt_cop(r["coste_min_cop"]), fmt_cop(r["coste_max_cop"]),
            fmt_cop(r["coste_tipico_cop"]), fmt_cop(r["colombia_min_cop"]), fmt_cop(r["colombia_max_cop"]), ("%.3f" % r["U_brix_k2"]).rstrip("0"),
            "%d–%d" % tuple(h) if h else "—"))
    table = "\n".join(lines)
    print(table)
    if "--md" in sys.argv:
        with open(os.path.join(HERE, "comparativa_costes.md"), "w", encoding="utf-8") as f:
            f.write("# O_RTMk — coste y prestaciones por modelo\n\nPrecios de 2026-12, EUR con IVA y sin envío. "
                    "Generado por `modelos/comparativa_costes.py` a partir de `modelos/*/costes.json`.\n\n"
                    "Pesos colombianos: conversión directa a %s COP/€ (%s, `modelos/tipo_cambio.json`).\n\n"
                    "«Comprando desde Colombia»: lo que se pide al extranjero (prisma, filtro, sensor, placas...) sin el IVA europeo, "
                    "con el envío de su origen (EE. UU. por casillero %d–%d USD, China %d–%d USD, UE %d–%d USD), arancel de 0–10 %% si el pedido "
                    "pasa de %d USD e IVA del 19 %%: desde EE. UU. solo por encima de 200 USD (TLC), desde China y la UE desde el primer dólar "
                    "(art. 428 j del Estatuto Tributario; el Decreto 1474 de 2025 cayó con la Sentencia C-079 de 2026); lo de ferretería, tienda "
                    "de electrónica o mecanizado, al precio europeo convertido. "
                    "Supuestos en `modelos/importacion_colombia.json`: es un orden de magnitud, no un cálculo aduanero.\n\n" % (
                        fmt_cop(COP), CAMBIO["fecha"], *(IMP["origenes"][o]["envio_usd_" + e] for o in ("EEUU", "China", "UE") for e in ("min", "max")),
                        IMP["umbral_arancel_usd"]) + table + "\n")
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
