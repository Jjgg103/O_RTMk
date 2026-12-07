# O_RTMk — coste y prestaciones por modelo

Precios de 2026-12, EUR con IVA y sin envío. Generado por `modelos/comparativa_costes.py` a partir de `modelos/*/costes.json`.

Pesos colombianos: conversión directa a 3.780 COP/€ (2026-12-04, `modelos/tipo_cambio.json`).

«Comprando desde Colombia»: lo que se pide al extranjero (prisma, filtro, sensor, placas...) sin el IVA europeo, con el envío de su origen (EE. UU. por casillero 8–20 USD, China 5–30 USD, UE 15–40 USD), arancel de 0–10 % si el pedido pasa de 200 USD e IVA del 19 %: desde EE. UU. solo por encima de 200 USD (TLC), desde China y la UE desde el primer dólar (art. 428 j del Estatuto Tributario; el Decreto 1474 de 2025 cayó con la Sentencia C-079 de 2026); lo de ferretería, tienda de electrónica o mecanizado, al precio europeo convertido. Supuestos en `modelos/importacion_colombia.json`: es un orden de magnitud, no un cálculo aduanero.

| Modelo | Coste (€) | Típico (€) | Coste (COP) | Típico (COP) | Comprando desde Colombia (COP) | U(k=2) °Bx | Montaje (h) |
|---|---|---|---|---|---|---|---|
| M1 — mínimo | 24–44 | 34 | 89.000–166.000 | 128.000 | 146.000–320.000 | ±1.5 | 3–5 |
| M2 — intermedio | 130–245 | 188 | 491.000–926.000 | 709.000 | 562.000–1.207.000 | ±0.1 | 10–20 |
| M2 — sin Peltier | 104–200 | 152 | 393.000–756.000 | 575.000 | 471.000–1.048.000 | ±0.11 | 8–16 |
| M3 — completo | 342–964 | 653 | 1.293.000–3.644.000 | 2.468.000 | 1.265.000–4.136.000 | ±0.02 | 20–40 |
| M3 ultra — compacto con FPGA | 802–2218 | 1510 | 3.032.000–8.384.000 | 5.708.000 | 2.968.000–9.160.000 | ±0.008 | 30–60 |
