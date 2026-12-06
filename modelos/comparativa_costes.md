# O_RTMk — coste y prestaciones por modelo

Precios de 2026-12, EUR con IVA y sin envío. Generado por `modelos/comparativa_costes.py` a partir de `modelos/*/costes.json`.

Pesos colombianos: conversión directa a 3.780 COP/€ (2026-12-04, `modelos/tipo_cambio.json`).

«Comprando desde Colombia»: lo que se pide al extranjero (prisma, filtro, sensor, placas...) sin el IVA europeo, con 15–40 USD de envío por pedido, arancel de 0–10 % si el pedido pasa de 200 USD e IVA del 19 % si pasa de 50 USD (Decreto 1474 de 2025); lo de ferretería, tienda de electrónica o mecanizado, al precio europeo convertido. Supuestos en `modelos/importacion_colombia.json`: es un orden de magnitud, no un cálculo aduanero.

| Modelo | Coste (€) | Típico (€) | Coste (COP) | Típico (COP) | Comprando desde Colombia (COP) | U(k=2) °Bx | Montaje (h) |
|---|---|---|---|---|---|---|---|
| M1 — mínimo | 24–44 | 34 | 89.000–166.000 | 128.000 | 129.000–320.000 | ±1.50 | 3–5 |
| M2 completo (detector + Peltier) | 127–235 | 181 | 480.000–888.000 | 684.000 | 590.000–1.188.000 | ±0.10 | 10–20 |
| M2 sin Peltier (detector + NTC calibrada) | 99–185 | 142 | 374.000–699.000 | 537.000 | 461.000–1.001.000 | ±0.11 | 10–20 |
| M3 — completo | 339–954 | 646 | 1.281.000–3.606.000 | 2.444.000 | 1.438.000–4.213.000 | ±0.02 | 20–40 |
