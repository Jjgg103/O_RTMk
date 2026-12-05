# O_RTMk — refractómetro digital de ángulo crítico

Autor: Juan José García Gil. Desarrollado con la ayuda de Claude (Anthropic), asistente de
inteligencia artificial, a través de Claude Code.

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
| `docs/`   | `modelo_fisico.pdf` (fundamentos y verificación), `guia_tecnica.pdf` (uso, formatos, CAD, arquitectura), `figuras/` | pdfLaTeX |

## Compilar y probar

```bash
cd engine
cmake --preset release && cmake --build --preset release -j
ctest --preset release                 # 19 pruebas + una medida de demostración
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

Muestras: `aire`, `agua`, `sacarosa:<°Bx>`, `n:<nD>[:V[:dn/dT[:k]]]`.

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
termostatado a 20 °C (coeficientes térmicos de Schott en cero hasta que se introduzcan los de la
colada); la sacarosa hereda la dispersión y el coeficiente térmico del agua, y la tabla ICUMSA
(cada 5 °Bx) debe contrastarse con la norma SPS-3 antes de un uso metrológico. Detalles en
`docs/modelo_fisico.pdf`, sección «Hipótesis y limitaciones».
