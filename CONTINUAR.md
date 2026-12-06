# Cómo continuar en la siguiente sesión

Estado al 2026-12-06. Todo está en commits; el último es `af09ea0` (PDF del M3). No hay cambios
pendientes. Remoto: https://github.com/Jjgg103/O_RTMk (privado), rama `main` con seguimiento de `origin/main`.

## Qué quiere el usuario

- Los modelos **no se van a fabricar todavía**: son un **estudio de coste**. Lo importante es cuánto
  cuesta fabricar cada uno (desde cero, sin descontar lo que ya tiene) y qué precisión da.
- Los costes van en **euros y en pesos colombianos** (COP). El cambio está en `modelos/tipo_cambio.json`
  (3.780 COP/€, 2026-12-04); todo lo que muestra COP lo lee de ahí.
- Le importa que la física sea realista: pidió incluir el **calor de la electrónica** y la
  **eficiencia real de la Peltier**, y que la interfaz **explique** qué hace cada pieza (no «cajas verdes»).
- Elecciones del M2: presupuesto de 80–150 €, sensor de línea, Peltier. Tiene Raspberry Pi,
  Arduino/ESP32 y una webcam.
- Prefiere ver los resultados abiertos: la interfaz (`DISPLAY=:0`) o FreeCAD en su pantalla.

## Dónde estamos

| Modelo | Coste | Típico | U(k=2) | Estado |
|---|---|---|---|---|
| **M1 mínimo** | 24–44 € (89.000–166.000 COP) | 34 € | ±1,5 °Bx | Terminado: CAD, motor sobre el CAD, interfaz, montaje (12 pasos), plantillas, PDF |
| **M2 completo** | 127–235 € (480.000–888.000 COP) | 181 € | ±0,10 °Bx | Terminado: CAD (75 piezas, electrónica con cables), motor (detector + PID + térmico con electrónica), montaje (19 pasos), plantillas, PDF (12 págs.) |
| M2 sin Peltier | 99–185 € (374.000–699.000 COP) | 142 € | ±0,11 °Bx | variante en `costes.json` |
| **M3 completo** | 339–954 € (1.281.000–3.606.000 COP) | 646 € | ±0,02 °Bx | Terminado: CAD (73 piezas), incertidumbre, térmico con electrónica, montaje (17 pasos), PDF (13 págs.) |

Los tres modelos tienen pestañas en la interfaz (selector «Modelo» arriba a la izquierda):
- M1 y M2: Diseño CAD, Montaje, Óptica, Térmico, Medida (+ Electrónica, Sensor y Costes en el M2).
- M3: Diseño CAD, Montaje, Electrónica, Térmico y Costes. Óptica y Medida se ocultan porque el motor
  no calcula la óptica del M3 a partir de su CAD.

Panel publicado con la comparativa de costes (privado, del usuario):
https://claude.ai/artifact/U2VHMpMW5uh3mdmaT2p8NA (slug `dadbeac1-f9f2-4ee3-b346-bfe8c10dcdaf`).
Se alimenta de `modelos/comparativa/*.csv`. Si cambian los costes: `python3 modelos/comparativa_costes.py
--md --csv`, subir los CSV con `upload_asset` y apuntar `datasets/<nombre>.source.url` al nuevo blob
con `db_write` (merge). Versiones actuales: modelos v5, partidas v4, sensibilidad_m2 v2.

## Resultados clave

**Térmico** (`ortmk termico`, 28 °C de ambiente, muestra de nevera, consigna 20 °C):

| | M2 | M3 |
|---|---|---|
| Peltier | 20 mm, DRV8874, disipador 40 mm (2 K/W) | 30 mm / 71 pares (5 A, 8,6 V), DRV8874, disipador 40 mm |
| Cara de medida − sensor | 0,77 °C | 0,04 °C |
| Eficiencia Peltier | 3,1 | 7,7 |
| Disipador | 33 °C | 30,5 °C |
| Consumo total | 3,3 W (0,28 A a 12 V) | 1,8 W (0,15 A) |
| Límite sin saturar | ~30 °C de ambiente | ~35 °C (a 38 °C sube a 21,4 °C) |

- El calentamiento del aire por la electrónica (`calentamiento_aire_K_W`: 0,5 con deflector, 1,5
  sin él, 3–4 en caja cerrada) es un **supuesto**, no cálculo. Está dicho en los PDF.
- El M2 antiguo (disipador 25 mm, DRV8871) se saturaba a 28 °C; por eso se cambió.

**M2:** sensor a 45,8 mm del prisma, n = 1,3233–1,4841 (0–78 °Bx); ruido del borde ±0,6 px. Sin
motor de vibración ±0,70 °Bx; sin patrón de sacarosa ±0,25; sin mejillas ±0,16.

**M3:** n = 1,30–1,54 (píxeles 182–3465). Incertidumbre repartida: calibración, ruido, termómetro,
gradiente y filtro aportan 5–7·10⁻⁶ cada uno (u = 1,36·10⁻⁵). El método de borde «modelo» es el
único sin error sistemático (7·10⁻⁶ frente a 3·10⁻⁴ del gradiente).

**Muestras** (`ortmk muestras`): agua, sacarosa, glucosa, sal, agua_mar, etanol, glicerina, miel,
aceite_oliva, aceite_girasol. Con el M2 a 23 °C, etanol y miel dejan unas décimas de error (la ATC
es la del agua); el M3 mide a 20 °C y no lo tiene.

## Estructura

```
engine/                        Motor C++20 (CMake presets). 34 pruebas en tests/test_main.cpp
  include/ortmk/Design.hpp       diseno.json → estructuras (DetectorSpec, ControlSpec con datos tec_*)
  include/ortmk/LaserOptics.hpp  abanico láser, regla, detector Monte Carlo (M1, M2)
  include/ortmk/Thermal.hpp      térmico 2D: PID, Peltier física, disipador, electrónica, mejillas, puentes 3D
  include/ortmk/InstrumentBudget.hpp  presupuesto de incertidumbre del M3
  include/ortmk/Sample.hpp       catálogo de muestras (tablas + propiedades térmicas)
  apps/ortmk_cli.cpp             CLI `ortmk` (ver `ortmk ayuda`)
modelos/
  tipo_cambio.json               EUR → COP
  comparativa_costes.py          costes.json → comparativa_costes.{json,md}, comparativa/*.csv
  comun/                         exportar_diseno.py, cad_comun.py (placas, cables, choques), figuras3d.py
  M1_minimo/                     cad/, diseno.json, montaje.json, fabricacion/, docs/m1_minimo.pdf
  M2_intermedio/                 cad/m2_cad.py, diseno.json, electronica.json, escenario_m2.json, costes.json,
                                 montaje.json, fabricacion/plantillas_m2.pdf, docs/m2_intermedio.pdf
  M3_completo/                   cad/m3_cad.py (+ geometria_m3.json del motor), diseno.json, electronica.json,
                                 escenario_m3.json, costes.json, montaje.json, docs/m3_completo.pdf
interfaz/                      .NET 8 + Avalonia 11.3. MainViewModel.cs (+ .M2.cs: electrónica, sensor,
                               costes, escenario del modelo), MainWindow.axaml, Vistas/Vista3D.cs, Servicios/Motor.cs
docs/                          modelo_fisico.pdf y guia_tecnica.pdf (motor general, anteriores al M1)
```

## Comandos

```bash
# Motor
cd engine && cmake --preset release && cmake --build --preset release && ./cmake-build-release/ortmk_tests

# CAD con colores (necesita GUI: vale Xvfb :77) y exportación
DISPLAY=:77 freecad modelos/M2_intermedio/cad/m2_cad.py
ORTMK_FCSTD=modelos/M2_intermedio/cad/M2_intermedio.FCStd freecadcmd modelos/comun/exportar_diseno.py
#   igual con M3_completo/cad/m3_cad.py; el M3 necesita antes:
engine/cmake-build-release/ortmk geometria --salida modelos/M3_completo/cad/geometria_m3.json

# Térmico de un modelo
B=engine/cmake-build-release/ortmk
$B termico --diseno modelos/M3_completo/diseno.json --escenario modelos/M3_completo/escenario_m3.json [--T-amb 35]

# Costes y documentación
python3 modelos/comparativa_costes.py --md --csv
python3 modelos/M2_intermedio/docs/figuras/generar_figuras_m2.py      # luego pdflatex ×2 en docs/
python3 modelos/M3_completo/docs/figuras/generar_figuras_m3.py        # ~1 min; luego pdflatex ×2
python3 modelos/M2_intermedio/fabricacion/generar_plantillas_m2.py

# Interfaz
cd interfaz && dotnet build ORTMk.sln -c Release
DISPLAY=:0 interfaz/ORTMk.App/bin/Release/net8.0/ORTMk          # en la pantalla del usuario
```

## Siguientes pasos posibles

- **Precios reales:** pedir presupuesto del prisma N-SF11 a medida y del mecanizado del M3; son las
  partidas más inciertas (pueden variar el triple). Quizá también un coste en COP comprando en
  Colombia (envío, arancel, IVA del 19 %), ahora es solo conversión directa.
- **M3 sobre su CAD:** la óptica y la incertidumbre usan el instrumento interno del motor, no
  `diseno.json` (el térmico sí). Para habilitar Óptica/Medida del M3 en la interfaz haría falta que
  el motor leyera la óptica del diseño de tipo «instrumento».
- **dn/dT del N-SF11:** el catálogo solo tiene coeficientes térmicos del N-BK7; el M3 usa una cota de
  ±5·10⁻⁶/K (pesa 2·10⁻⁷). Si se consiguen las constantes de Schott, van en `engine/src/Optics.cpp`.
- **Interfaz, detalles:** con el M2, Óptica y Medida aún dicen «regla» y «pantalla» en algunos textos;
  en el diagrama de bloques los nombres largos se salen de la caja; la barra superior se monta a
  1280 px de ancho.
- **M1, menores:** dientes de sierra en la vista 3D (algoritmo del pintor); el térmico no incluye el
  panel ni los tacos de DM.

## Trucos aprendidos

- **Interfaz sin pantalla:** Xvfb en `:77`, `export DISPLAY=:77`, `xdotool` para pulsar e
  `import -window root` para capturar. Combo «Modelo» en (152,24); M2 en (147,88), M3 en (147,117);
  pestañas en y = 75. Tras crear archivos nuevos de un modelo, pulsar «Recargar».
- **Cerrar mi copia de la app:** `pkill -f 'net8.0/[O]RTMk'` mata **también la del usuario**. Mejor
  buscar el PID de la copia en `:77` y matar solo ese. Siempre en un comando aparte (si no, mata la shell).
- **FreeCAD con GUI:** el script debe terminar con `os._exit(0)`. Las figuras 3D se hacen con
  matplotlib desde `solidos3d` (`modelos/comun/figuras3d.py`), no con capturas de FreeCAD.
- **CAD:** no mezclar «mm» con parámetros sin unidad en expresiones; los alias se leen con `.lstrip("'")`.
  Las piezas nuevas pueden chocar con cables o tubos: el script avisa «se solapan» y hay que recortar.
- **Térmico:** el índice 2 de `thermalCatalog` debe seguir siendo el agua (añadir materiales al final).
  Subir el límite de potencia del PID no siempre ayuda: más corriente en la Peltier puede enfriar menos.
  Una pieza partida por un hueco pasante no tiene conexión en la sección: para eso están los puentes 3D.
- **Sacarosa y otras muestras:** heredan dispersión y dn/dT del agua; la incertidumbre añade
  términos a priori (ATC ±10 %, dispersión ±20 %).
- **Láser:** el borde no es un escalón (Fresnel sube durante ~100 px antes de θc); por eso el detector
  hace dos pasadas.
- **LaTeX:** Unicode como Ω, ⁻⁵ o ‰ hay que traducirlo (función `tex()` de los generadores).
- **zsh:** `for x in "a b"` no parte palabras; para barridos, un bucle en Python.

## Convenciones

- Todo en español.
- Los commits terminan con `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- No hacer push sin que el usuario lo pida (el primero lo pidió el 2026-12-06).
