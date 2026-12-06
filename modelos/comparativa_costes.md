# O_RTMk — coste y prestaciones por modelo

Precios de 2026-12, EUR con IVA y sin envío. Generado por `modelos/comparativa_costes.py` a partir de `modelos/*/costes.json`.

Pesos colombianos: conversión directa a 3.780 COP/€ (2026-12-04, `modelos/tipo_cambio.json`).

«Comprando desde Colombia»: lo que se pide al extranjero (prisma, filtro, sensor, placas...) sin el IVA europeo, con 15–40 USD de envío por pedido, arancel de 0–10 % si el pedido pasa de 200 USD e IVA del 19 % si pasa de 50 USD (Decreto 1474 de 2025); lo de ferretería, tienda de electrónica o mecanizado, al precio europeo convertido. Supuestos en `modelos/importacion_colombia.json`: es un orden de magnitud, no un cálculo aduanero.

| Modelo | Coste (€) | Típico (€) | Coste (COP) | Típico (COP) | Comprando desde Colombia (COP) | U(k=2) °Bx | Montaje (h) |
|---|---|---|---|---|---|---|---|
| M1 — mínimo | 24–44 | 34 | 89.000–166.000 | 128.000 | 129.000–320.000 | ±1.5 | 3–5 |
| M2 completo (detector + Peltier) | 130–245 | 188 | 491.000–926.000 | 709.000 | 602.000–1.226.000 | ±0.1 | 10–20 |
| M2 sin Peltier (detector + NTC calibrada) | 102–195 | 148 | 386.000–737.000 | 561.000 | 473.000–1.039.000 | ±0.11 | 10–20 |
| M3 — completo | 342–964 | 653 | 1.293.000–3.644.000 | 2.468.000 | 1.450.000–4.251.000 | ±0.02 | 20–40 |
| M3 ultra — compacto con FPGA | 786–2168 | 1477 | 2.971.000–8.195.000 | 5.583.000 | 3.056.000–8.712.000 | ±0.008 | 30–60 |
