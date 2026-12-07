# M3 ultra — solicitud de presupuesto (prisma de 14 mm y celda torneada)

Son las partidas más inciertas del ultra (`costes.json`):

| Partida | Estimación |
|---|---|
| Prisma N-SF11 a medida, 14 mm | 140–320 € |
| Cilindro interior de cobre dorado (tubo, brida, tapa) | 60–200 € |
| Cilindro exterior de aluminio con tapa fría | 60–180 € |
| Anillo de PEEK | 5–15 € |
| Ventanas de zafiro Ø6 × 1 mm con AR (4 ud.) | 32–100 € |

Juntas mueven el total del ultra en unos 600 €. Este texto es para enviarlo a talleres ópticos y de
mecanizado. Pida precio para **1 y 5 unidades**, con el plazo y el envío a Colombia por separado.
Cuando lleguen los precios, se ponen en `modelos/M3_ultra/costes.json` y se regenera la comparativa
(`python3 modelos/comparativa_costes.py --md --csv`).

Se adjunta el STEP `modelos/M3_ultra/cad/M3_ultra.step`; las piezas se llaman como en el CAD
(«Prisma», «CilindroInterior», «CilindroExterior», «TapaFria», «AnilloPEEK», «VentanaLED»,
«VentanaLente», «VentanaLaser1», «VentanaLaser2»).

---

## Prisma (texto para el taller óptico, en inglés)

> **Request for quotation — custom trapezoidal prism, N-SF11, 14 mm**
>
> Quantity: 1 and 5 pcs (please quote both).
>
> - Glass: SCHOTT N-SF11 (or CDGM H-ZF13 equivalent, nd ≈ 1.7847; please state which).
> - Shape: isosceles trapezoid prism, cross-section constant along its 8.0 mm length.
>   - Long face (measuring face): 14.00 mm × 8.00 mm.
>   - Short face (base): 5.60 mm × 8.00 mm.
>   - Height between long and short face: 5.62 mm.
>   - Angle between the long face and each sloped face: **53.21° ± 0.05°** (both sides).
> - The four corners of the long face are ground so that the prism fits in a Ø14.0 mm bore
>   (it sits inside a turned cylinder). Please confirm this is possible without chipping.
> - Polished faces: long face and both sloped faces. Surface figure λ/4 at 633 nm, surface quality 60-40
>   (40-20 on the long face if the price difference is small). Short base face: fine ground.
> - Edges: protective bevels ≤ 0.2 mm; the long-face edges must stay sharp enough not to trap liquid.
> - Coating: none on the long face (it touches liquid samples). Optional single-layer MgF₂ AR at 589 nm on
>   the two sloped faces: please quote with and without.
> - Please include the lead time and the shipping cost to Colombia by courier.

## Ventanas (texto para el taller óptico o un catálogo, en inglés)

> **Request for quotation — sapphire windows**
>
> Quantity: 4 and 20 pcs.
>
> - Sapphire (C-plane or random orientation), Ø6.0 mm (+0/−0.05) × 1.0 mm.
> - Both faces polished, 60-40, parallelism ≤ 3 arcmin.
> - AR coating on both faces: broadband 580–830 nm (they pass 589 nm light and 808 nm laser light),
>   R < 1 % per face.
> - A catalogue part close to this is fine; please state the exact part.

## Celda (texto para el taller de mecanizado, en español)

> **Solicitud de presupuesto: celda de dos cilindros concéntricos (torneado de precisión)**
>
> Cantidad: 1 y 5 juegos.
>
> 1. **Cilindro interior** (pieza «CilindroInterior»): cobre electrolítico (Cu-ETP o Cu-OF), de una pieza o soldado.
>    - Camisa que abraza el prisma: Ø 14,0 mm interior (H7), Ø 15 mm exterior, 6,75 mm de alto.
>    - Brida de Ø 15 × 1 mm sobre el prisma y, encima, la cámara de muestra: tubo de Ø 7,0 mm interior y Ø 9,0 mm
>      exterior, 6 mm de alto (unos 0,23 mL), cerrado por una tapa de 1 mm del mismo cobre.
>    - Banda de 3,5 mm de alto en la cara exterior del tubo, donde apuntan los láseres, para un recubrimiento
>      negro absorbente (cotizarlo aparte si lo hacen).
>    - Tres pasos para capilares de acero inoxidable de Ø 0,9 mm (entrada, salida y toma del sensor de presión)
>      por la tapa, y un alojamiento para un termistor de vidrio en la brida (posición en el STEP).
>    - **Dorado** de 1–2 µm sobre níquel en las caras que tocan la muestra (cotizar con y sin dorado).
>    - Cara de la brida que apoya en el prisma: Ra ≤ 0,4 µm, planitud ≤ 0,01 mm.
> 2. **Cilindro exterior y tapa fría** («CilindroExterior», «TapaFria»): aluminio 6061-T6.
>    - Ø 22 mm × 21 mm, con un hueco interior de Ø 18 mm y 17 mm de alto; la holgura con el cilindro interior
>      se llena de nitrógeno seco, así que debe quedar estanca y llevar una válvula de llenado (indicar cómo
>      lo sellarían).
>    - Cuatro alojamientos para ventanas de Ø 6 × 1 mm (entrada y salida de luz, dos láseres), con los ejes
>      según el STEP.
>    - Tapa fría de Ø 22 × 1 mm, plana, para una Peltier de 15 × 15 mm con agujero central para los capilares
>      (planitud ≤ 0,02 mm, Ra ≤ 0,8 µm).
>    - Serpentín: capilar de Ø 0,8 mm × 150 mm enrollado y soldado (o pegado con epoxi térmico) a la pared
>      exterior; indicar qué prefieren.
> 3. **Anillo de PEEK** («AnilloPEEK»): Ø 18 × Ø 15 × 1 mm, separa la camisa del prisma del cilindro exterior.
>
> Tolerancias generales ISO 2768-f.

Notas para usted (no van en la solicitud):
- Las cotas salen de `celda.json` (las regiones del modelo axisimétrico) y del CAD. Compruébelas con
  el STEP antes de enviar: este texto resume el CAD, no sustituye a un plano acotado.
- El volumen de 0,23 mL y la holgura de nitrógeno se usan en `ortmk celda`: si el taller propone
  otras medidas, se cambian en `celda.json` y se vuelve a simular.
- El ángulo de 53,21° es el mismo del M3 (β que centra el rango n = 1,30–1,54 en el sensor).
- El dorado evita que el cobre reaccione con las muestras (zumos ácidos, salmueras).
