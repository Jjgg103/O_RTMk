# O_RTMk — refractómetro digital de ángulo crítico

![Trazado de rayos del diseño de referencia: el LED ilumina el prisma, y la luz reflejada en el ángulo crítico llega a un píxel distinto del sensor según el índice de la muestra](docs/figuras/geometria.png)

Diseño completo, simulado en software, de un refractómetro digital que mide el índice de refracción y los grados Brix de un líquido, como los que usan la industria de alimentos y bebidas y los laboratorios.

- **Cómo mide:** unas gotas de muestra sobre un prisma de vidrio. La luz que llega por encima del ángulo crítico se refleja por completo, y una lente lleva cada ángulo a un píxel de un sensor lineal. El borde entre zona clara y oscura da el índice, que se corrige a 20 °C y se pasa a °Brix.
- **Qué hace el programa:** un motor en C++20 simula la óptica, el sensor, el calor y la incertidumbre de la medida sobre la geometría que sale del CAD de FreeCAD. Una interfaz en C# muestra el diseño en 3D y lo que calcula el motor.
- **Resultado:** en una medida simulada de sacarosa a 20 °Bx, el motor recupera el índice con un error de 2·10⁻⁶. El presupuesto de incertidumbre da ±0,02 °Bx (k = 2) para el modelo de referencia (M3), y el estudio de costos compara cinco versiones, de 24 € a 2.218 €.

Es un diseño simulado: ninguno de los modelos se ha construido todavía.

> **In English:** a complete, software-simulated design of a critical-angle digital refractometer (refractive index and °Brix). A C++20 engine models the optics, line sensor, heat transfer and measurement uncertainty on geometry exported from FreeCAD; a C#/Avalonia app shows the design in 3D. Includes a cost study of five versions. Not yet built in hardware.

**Compilar, probar y medir** (CMake y un compilador de C++20):

```bash
cd engine
cmake --preset release && cmake --build --preset release -j
./cmake-build-release/ortmk_tests                                   # 40 pruebas
./cmake-build-release/ortmk medir --muestra sacarosa:20 --T 25 --metodo modelo
```

---

## Detalle del proyecto

Autor: Juan José García Gil. Desarrollado con la ayuda de Claude (Anthropic), asistente de
inteligencia artificial, a través de Claude Code.

> Estado del trabajo, resultados clave, pendientes y trucos para retomarlo: **`CONTINUAR.md`**.
>
> Fundamento teórico e instrumental de todo el programa, en forma de artículo:
> **`docs/articulo/articulo_ortmk.pdf`** (17 págs.).

Refractómetro por **luz reflejada**: unas gotas de muestra sobre la cara de medida de un prisma de
vidrio de índice alto (N-SF11), iluminado desde dentro con un LED filtrado a 589,3 nm. La luz que
llega por encima del ángulo crítico θc = arcsin(n_muestra/n_prisma) se refleja totalmente; una lente
enfocada a infinito lleva cada ángulo a un píxel de un sensor lineal CCD (TCD1304), y la posición
del borde claro/oscuro da el índice de refracción. El instrumento entrega n a la temperatura de
medida, nD20 compensado (ATC) y °Brix (ICUMSA).

| Carpeta   | Contenido | Herramienta |
|-----------|-----------|-------------|
| `engine/` | Motor físico en C++20, sin dependencias: materiales, óptica, radiometría, detector, análisis, calibración, CLI `ortmk` y pruebas | CLion / CMake |
| `cad/`    | Macro de FreeCAD que construye el conjunto óptico (prisma, lente, sensor, LED, rayos) a partir de la geometría que exporta el motor; `O_RTMk.FCStd` y `O_RTMk.step` | FreeCAD 1.1 |
| `docs/`   | `articulo/articulo_ortmk.pdf` (artículo: fundamento teórico e instrumental de los cuatro modelos y arquitectura del programa), `modelo_fisico.pdf` (fundamentos y verificación), `guia_tecnica.pdf` (uso, formatos, CAD, arquitectura), `figuras/` | pdfLaTeX |
| `modelos/M1_minimo/` | Modelo casero mínimo: CAD paramétrico, `diseno.json`, documentación | FreeCAD 1.1, pdfLaTeX |
| `modelos/M2_intermedio/` | Modelo intermedio (sensor de línea + Peltier): CAD con la electrónica y los cables, `diseno.json`, `electronica.json`, montaje, plantillas, escenario térmico, PDF | FreeCAD 1.1, pdfLaTeX |
| `modelos/M2_sin_peltier/` | El M2 sin control de temperatura (NTC calibrada y ATC, alimentado por USB): mismo CAD con sus parámetros, electrónica, montaje, plantillas, escenario térmico y costes | FreeCAD 1.1 |
| `modelos/M3_completo/` | Instrumento de referencia: CAD (óptica de `ortmk geometria`, montura termostatada, electrónica), `electronica.json`, `montaje.json`, escenario térmico, costes, PDF | FreeCAD 1.1, pdfLaTeX |
| `modelos/M3_ultra/` | M3 compacto y automatizado: celda de cilindros concéntricos (`celda.json`, `ortmk celda`), FPGA en protoboard (`fpga/`, se carga con UFBR), programa de adquisición con IA (`pc/`), CAD, electrónica, montaje y costes | FreeCAD 1.1, GHDL, UFBR (openXC7), Python 3 |
| `modelos/comun/` | Exportador CAD → `diseno.json` y utilidades de CAD (`cad_comun.py`), comunes a los modelos | FreeCAD 1.1 |
| `modelos/*/costes.json`, `modelos/comparativa_costes.py` | Lista de materiales con precios de cada modelo y comparativa de coste y prestaciones | Python 3 |
| `interfaz/` | Interfaz gráfica que toma el diseño del CAD y muestra lo que calcula el motor (óptica, calor, medida) | .NET 8, Avalonia 11 |

## Modelos caseros por presupuesto

| Modelo | Qué es | Estado |
|---|---|---|
| **M1 — mínimo** (24–44 €, ±1,5 °Bx) | Puntero láser 650 nm + varilla de vidrio (abanico) + prisma N-BK7 + muestra en un pocillo de una placa de aluminio + regla en una pantalla. Sin control de temperatura: termómetro de sonda ±1 °C y ATC | hecho |
| **M2 — intermedio** (130–245 €, ±0,10 °Bx) | La óptica del M1 con un sensor de línea TCD1304 en lugar de la regla, NTC calibrada y Peltier + PID | hecho: CAD, motor, electrónica, montaje (19 pasos), plantillas, costes y PDF |
| **M2 — sin Peltier** (104–200 €, ±0,11 °Bx) | El M2 sin Peltier, disipador, ventilador ni fuente de 12 V: la placa sigue a la sala, la NTC la mide y la ATC corrige; todo por el USB del ordenador | hecho: CAD, motor, electrónica, montaje (16 pasos), plantillas y costes; sin PDF propio (el del M2 lo trata) |
| **M3 — completo** (342–964 €, ±0,02 °Bx) | El diseño de referencia descrito arriba (TCD1304, LED 589 nm, N-SF11, montura termostatada con Pt100 y Peltier) | hecho: CAD, electrónica, motor (sensor, incertidumbre y térmico sobre la óptica de su CAD), montaje (17 pasos), costes y PDF |
| **M3 ultra — compacto con FPGA** (802–2.218 €, ±0,008 °Bx) | Óptica del M3 reducida (prisma de 14 mm, filtro de 3 nm, ADC de 16 bits); muestra encerrada en una celda de cilindros concéntricos con nitrógeno en el hueco, Peltier sin ventilador y láser de 808 nm para el ajuste fino; presión de la muestra (MS5837) y transitorios (piezoeléctricos); FPGA Cmod A7 en protoboard cargada con UFBR; una IA (Claude) dirige la medida | hecho: celda en el motor, FPGA (simulada y con bitstream), programa de adquisición, CAD, electrónica, montaje (14 pasos), costes y PDF (`modelos/M3_ultra/docs/m3_ultra.pdf`) |

Los modelos son, por ahora, un **estudio de coste**: cuánto cuesta fabricar cada uno y qué se gana.
`python3 modelos/comparativa_costes.py --md --csv` suma las listas de materiales y escribe
`modelos/comparativa_costes.md`:

| Modelo | Coste (€) | Típico (€) | Coste (COP) | Comprando desde Colombia (COP) | U(k=2) °Bx | Montaje (h) |
|---|---|---|---|---|---|---|
| M1 — mínimo | 24–44 | 34 | 89.000–166.000 | 146.000–320.000 | ±1,5 | 3–5 |
| M2 — intermedio (detector + Peltier) | 130–245 | 188 | 491.000–926.000 | 562.000–1.207.000 | ±0,10 | 10–20 |
| M2 — sin Peltier (detector + NTC calibrada) | 104–200 | 152 | 393.000–756.000 | 471.000–1.048.000 | ±0,11 | 8–16 |
| M3 — completo | 342–964 | 653 | 1.293.000–3.644.000 | 1.265.000–4.136.000 | ±0,02 | 20–40 |
| M3 ultra — compacto con FPGA | 802–2.218 | 1.510 | 3.032.000–8.384.000 | 2.968.000–9.160.000 | ±0,008 | 30–60 |

El M2 y el M3 llevan un sensor ambiental BME280 (presión, temperatura y humedad del aire). Con la
celda abierta, la presión apenas cuenta (≤ 2·10⁻⁶ en índice); solo pesa con la muestra encerrada,
como en el M3 ultra, donde la mide un MS5837 y se corrige a 1 atm.

Son precios estimados (2026-12, con IVA y sin envío) de tiendas online y catálogos, no presupuestos
de proveedor. «Coste (COP)» es una conversión directa a 3.780 COP/€ (`modelos/tipo_cambio.json`).
«Comprando desde Colombia» quita el IVA europeo a lo que se pide fuera y suma el envío según el origen
del pedido (EE. UU. por casillero, China, UE), un arancel de 0–10 % si el pedido pasa de 200 USD y el IVA
del 19 %: desde EE. UU. solo por encima de 200 USD (TLC); desde China y la UE, desde el primer dólar
(art. 428 j del Estatuto Tributario; el umbral de 50 USD del Decreto 1474 de 2025 cayó con la Sentencia
C-079 de 2026). Los supuestos están en `modelos/importacion_colombia.json`. Las partidas más inciertas
del M3 son el prisma y la montura, y las del ultra el prisma de 14 mm y la celda:
`modelos/M3_completo/fabricacion/solicitud_presupuesto.md` y
`modelos/M3_ultra/fabricacion/solicitud_presupuesto.md` son las solicitudes de presupuesto listas para
enviar a los talleres.

En el M1 **el motor hace las cuentas sobre el CAD**: `exportar_diseno.py` corta cada pieza de
FreeCAD por el plano de incidencia y escribe `diseno.json` (polígonos, materiales, profundidad
efectiva = volumen/área para conservar la masa, láser, varilla, pantalla, sonda). Sobre esa
geometría el motor traza el abanico láser hasta la regla, convierte lecturas en n/nD20/°Brix,
calcula el presupuesto de incertidumbre y simula la transferencia de calor transitoria entre
piezas (conducción con resistencias de contacto, convección, radiación, evaporación,
termómetro con retardo, puentes 3D entre las mitades de la placa que separa el pocillo). Resultado:
±1,5 °Bx (k = 2), dominado por la lectura a ojo; con una muestra de nevera hay que esperar ~2 min. Detalles en `modelos/M1_minimo/docs/m1_minimo.pdf`.

**Construirlo:** `modelos/M1_minimo/montaje.json` es la guía de montaje en 12 pasos (qué hacer,
cómo comprobarlo, precauciones); aparece en la pestaña *Montaje* de la interfaz con las piezas
resaltadas en 3D y en la sección «Montaje paso a paso» del PDF. `fabricacion/plantillas_m1.pdf`
contiene la plantilla de montaje 1:1, la regla de la pantalla y la plantilla de taladrado.

**M2 y M3.** Cada uno tiene su `README.md` y su PDF (`modelos/M2_intermedio/docs/m2_intermedio.pdf`,
`modelos/M3_completo/docs/m3_completo.pdf`) con la lista de materiales en € y COP, la electrónica
(qué hace cada placa, dónde va, cuánto calor disipa, los cables), el control de temperatura con la
Peltier, la incertidumbre y el montaje. El modelo térmico incluye el calor de la electrónica, el
disipador y la Peltier con las ecuaciones del módulo: el M2 mantiene 20 °C hasta unos 30 °C de
ambiente y el M3 hasta unos 35 °C. Las piezas que tocan la sección térmica sin estar en ella (panel
y tacos de DM, cuñas, tapa) entran como «anclajes»: un nudo con su masa, su contacto y su pérdida al
aire (`--sin-anclajes` los quita). El M2 sin Peltier (`modelos/M2_sin_peltier/`) se simula igual con
`escenario_m2_sin_peltier.json`: la placa sigue a la sala y la medida espera a que se iguale.

En el M3 y el M3 ultra la óptica del motor sale del CAD: si en FreeCAD se mueve la lente, el sensor o
el LED, el exportador lo pasa al instrumento (píxel del eje, desenfoque, eje de la lente, ángulo del
LED) y la simulación del sensor lo ve.

```bash
B=engine/cmake-build-release/ortmk
$B detector --diseno modelos/M2_intermedio/diseno.json --muestra sacarosa:20 --T 20
$B termico  --diseno modelos/M2_intermedio/diseno.json --escenario modelos/M2_intermedio/escenario_m2.json
$B optica --diseno modelos/M3_completo/diseno.json --muestra sacarosa:20     # óptica del M3: rayos LED → sensor
$B detector --diseno modelos/M3_completo/diseno.json --muestra sacarosa:20   # sensor del M3: borde y n ± σ
$B incertidumbre --diseno modelos/M3_completo/diseno.json --muestra sacarosa:20
$B termico  --diseno modelos/M3_completo/diseno.json --escenario modelos/M3_completo/escenario_m3.json
$B muestras                                                  # catálogo de muestras
```

**M3 ultra.** `modelos/M3_ultra/README.md` lo resume y `modelos/M3_ultra/docs/m3_ultra.pdf` lo documenta: la celda (`$B celda --celda modelos/M3_ultra/celda.json`),
la FPGA (`ufbr build … --board digilent-cmod-a7-35-dip`, con `UFBR_DATA=modelos/M3_ultra/fpga/placa`) y el
programa de adquisición con IA (`python3 modelos/M3_ultra/pc/adquisicion_ia.py --simulado sacarosa:20 --sin-ia`).

**Interfaz:** selector de modelo (M1, M2, M2 sin Peltier, M3, M3 ultra); la muestra se elige en un desplegable con el catálogo
del motor (`ortmk muestras`: agua, sacarosa, glucosa, sal, agua de mar, etanol, glicerina, miel, aceites, aire o un
índice dado), con la concentración en una casilla aparte; pestaña Celda para el M3 ultra; pestaña Comparar, que enfrenta cada modelo a un
refractómetro comercial (manual óptico, digital de bolsillo o Abbe) y marca en verde las ventajas, en
rojo las desventajas y sin color lo igualado (datos en `modelos/comparacion_refractometros.json`); vista 3D en la tarjeta gráfica (OpenGL, con búfer de
profundidad y antialiasing; sin OpenGL usa el algoritmo del pintor, y `ORTMK_3D=pintor` lo fuerza); tema claro, oscuro o el del sistema, con color de acento; el diseño se ve en 3D
con los colores del CAD (vista isométrica, frontal, superior o lateral, cónica u ortográfica,
corte por el plano del láser), y la óptica y el calor en la sección plana o en 3D. El abanico
láser se dibuja como una lámina continua translúcida.

```bash
DISPLAY=:0 freecad modelos/M1_minimo/cad/m1_cad.py     # parámetros → FreeCAD con colores (+ STEP); freecadcmd: sin colores
freecadcmd modelos/M1_minimo/cad/exportar_diseno.py    # FreeCAD → modelos/M1_minimo/diseno.json (llama a modelos/comun/)
B=engine/cmake-build-release/ortmk; D=modelos/M1_minimo/diseno.json
$B optica --diseno $D --muestra sacarosa:20 --T 22
$B regla --diseno $D --agua 13.3 --T-agua 22 --posicion 25.0 --T 22
$B incertidumbre --diseno $D --muestra sacarosa:20 --T 22
$B termico --diseno $D --muestra sacarosa:12 --T-muestra 8 --salida termico.json
python3 modelos/M1_minimo/fabricacion/generar_plantillas.py     # plantillas imprimibles
python3 modelos/M1_minimo/docs/generar_montaje_tex.py           # montaje.json → sección del PDF
python3 modelos/M1_minimo/docs/figuras/generar_figuras_m1.py    # figuras (incl. 3D)
cd interfaz && dotnet run --project ORTMk.App -c Release   # interfaz gráfica
```

## Compilar y probar

```bash
cd engine
cmake --preset release && cmake --build --preset release -j
./cmake-build-release/ortmk_tests     # 36 pruebas (o: ctest --preset release)
./cmake-build-release/ortmk ayuda
```

En CLion: abrir `engine/` (detecta `CMakePresets.json`).

## Ejemplos

```bash
B=engine/cmake-build-release/ortmk
$B diseno                                       # β, eje, focal, prisma, resolución, viñeteo
$B medir --muestra sacarosa:20 --T 25 --metodo modelo
$B calibrar --patrones agua,sacarosa:30,sacarosa:60,n:1.51 --metodo modelo --salida calibrado.json
$B analizar --perfil muestra.csv --referencia seco.csv --oscuridad osc.csv --T 23.4 --calibrado calibrado.json
$B geometria --salida cad/geometria.json && freecadcmd cad/ortmk_cad.py
```

Muestras: `aire`, `agua`, `sacarosa:<°Bx>`, `glucosa:<%>`, `sal:<%>`, `agua_mar:<‰>`, `etanol:<%>`,
`glicerina:<%>`, `miel:<% agua>`, `aceite_oliva`, `aceite_girasol`, `n:<nD>[:V[:dn/dT[:k]]]`
(`ortmk muestras` lista el catálogo con sus fuentes).

## Modelo físico (resumen)

- **Materiales**: vidrios por Sellmeier (catálogo Schott; coeficientes térmicos de Schott
  configurables), aire (Ciddor 1996), agua (IAPWS R9-97 + densidad de Tanaka 2001), sacarosa
  (tabla ICUMSA, interpolación monótona), líquido genérico (nD, número de Abbe, dn/dT, k).
  Índices relativos al aire.
- **Óptica**: ecuación del refractómetro n = sin β·√(n_p² − sin²ψ) + cos β·sin ψ, lente f·tan(ψ − ψa)
  → píxel; diseño de primer orden y trazado de rayos 2D (viñeteo; coincide con el modelo
  analítico a 10⁻¹² px).
- **Radiometría**: Fresnel complejo (reflexión total y total atenuada para muestras absorbentes),
  transmisión de las caras de entrada y salida, perfil angular de la iluminación, espectro de la
  fuente, integración en el píxel, PSF.
- **Detector**: disparo de Poisson, oscuridad, ruido de lectura, saturación y ADC.
- **Medida**: cociente (muestra − oscuridad)/(referencia − oscuridad); borde por gradiente (σ
  automático), umbral o **ajuste del modelo físico completo** (Brent); ATC y °Brix.
- **Calibración**: Levenberg–Marquardt sobre p0, f y β con patrones.

## Prestaciones simuladas (diseño de referencia)

| | gradiente | umbral | modelo |
|---|---|---|---|
| Repetibilidad σn (agua) | 3,1·10⁻⁵ | 3,3·10⁻⁵ | 5,4·10⁻⁶ |
| Error RMS tras calibrar con 4 patrones | 7,2·10⁻⁵ | 4,6·10⁻⁵ | 8,0·10⁻⁶ |

Resolución: 7,5·10⁻⁵ por píxel en el centro del rango 1,30–1,54 (≈ 0,005 °Bx con el método del
modelo). Las cifras se regeneran con `python3 docs/figuras/generar_figuras.py`.

## Hipótesis que hay que confirmar con el hardware

Los parámetros electrónicos del sensor son ilustrativos; la lente es ideal; el prisma se supone
termostatado a 20 °C (coeficientes térmicos de la hoja de datos de Schott para N-BK7 y N-SF11, no
medidos en la colada); la sacarosa hereda la dispersión y el coeficiente térmico del agua, y la tabla ICUMSA
(cada 5 °Bx) debe contrastarse con la norma SPS-3 antes de un uso metrológico. Detalles en
`docs/modelo_fisico.pdf`, sección «Hipótesis y limitaciones».

## Licencia

[MIT](LICENSE) © 2026 Juan José García Gil. Los componentes y datos de terceros conservan su propia licencia: ver [`AVISOS_TERCEROS.md`](AVISOS_TERCEROS.md).
