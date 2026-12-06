# M3 — solicitud de presupuesto (prisma y montura)

Son las dos partidas más inciertas del M3 (`costes.json`): el prisma (150–350 €) y la montura
mecanizada (40–200 €). Juntas pueden mover el total del M3 entre unos 340 y 950 €. Este texto es
para enviarlo a talleres ópticos y de mecanizado. Pida precio para **1 y 5 unidades**, con el
plazo y el envío a Colombia por separado. Cuando lleguen los precios, se ponen en
`modelos/M3_completo/costes.json` y se regenera la comparativa (`python3 modelos/comparativa_costes.py --md --csv`).

Referencia de catálogo (diciembre de 2026): Edmund Optics vende prismas rectos de N-SF11 de
10 mm a unos 164 USD la unidad (sin recubrimiento, de 1 a 5 unidades). Una pieza a medida de
20 mm no debería costar menos.

---

## Prisma (texto para el taller óptico, en inglés)

> **Request for quotation — custom trapezoidal prism, N-SF11**
>
> Quantity: 1 and 5 pcs (please quote both).
>
> - Glass: SCHOTT N-SF11 (or CDGM ZF13 / H-ZF13 equivalent, nd ≈ 1.7847; please state which).
> - Shape: isosceles trapezoid prism (cross-section constant along the 10 mm length).
>   - Long face (measuring face): 20.00 mm × 10.00 mm.
>   - Short face (base): 8.00 mm × 10.00 mm.
>   - Height between long and short face: 8.02 mm.
>   - Angle between the long face and each sloped face: **53.21° ± 0.05°** (both sides).
> - Polished faces: long face and both sloped faces. Surface figure λ/4 at 633 nm, surface quality 60-40
>   (40-20 on the long face if the price difference is small). Short base face: fine ground.
> - Edges: protective bevels ≤ 0.2 mm. Long-face edges must stay sharp enough not to trap liquid.
> - Coating: none on the long face (it touches liquid samples). Optional single-layer MgF₂ AR at 589 nm on the
>   two sloped faces: please quote with and without.
> - Please include the lead time and the shipping cost to Colombia by courier.

## Montura termostatada (texto para el taller de mecanizado, en español)

> **Solicitud de presupuesto: pieza de aluminio mecanizada (CNC)**
>
> Cantidad: 1 y 5 unidades.
>
> - Material: aluminio 6061-T6 (o 6082), anodizado negro mate opcional (indicar el precio de las dos opciones).
> - Bloque principal de 70 × 40 × 8 mm con:
>   - pocillo pasante de Ø 8 mm; debajo queda la cara de medida del prisma;
>   - cara inferior plana (planitud ≤ 0,02 mm), donde apoya la cara de medida del prisma;
>   - taladro ciego horizontal de Ø 3,0 × 15 mm, a media altura del bloque, para la vaina de la Pt100 (Ø 2,8 mm);
>     el fondo queda a 2 mm de la pared del pocillo;
>   - zona plana de 30 × 30 mm en la cara superior para la célula Peltier (planitud ≤ 0,02 mm, Ra ≤ 0,8 µm).
> - Dos mejillas de 3 mm que sujetan el prisma por sus caras trapezoidales, atornilladas bajo el bloque, y dos tubos ópticos (fuente y lente) según el modelo 3D adjunto.
> - Se adjunta el STEP: `modelos/M3_completo/cad/M3_completo.step` (piezas «Montura», «Mejillas», «TuboFuente» y «TuboLente»).
> - Tolerancias generales ISO 2768-m.

Notas para usted (no van en la solicitud):
- El ángulo de 53,21° sale de `ortmk geometria` (β que centra el rango n = 1,30–1,54 en el sensor).
  Un error de ±0,05° lo corrige la calibración con patrones; el presupuesto de incertidumbre ya
  supone ±0,03° de desviación típica.
- Si el taller solo trabaja con vidrio chino, H-ZF13 de CDGM equivale al N-SF11. Antes de cambiar,
  conviene comprobar el índice en el motor.
- Las medidas de los taladros y la sujeción del prisma deben comprobarse con el STEP antes de enviarlo. Este
  texto resume el CAD, no sustituye a un plano acotado.
