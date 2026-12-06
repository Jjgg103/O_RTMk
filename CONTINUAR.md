# Cómo continuar en la siguiente sesión

Estado al 2026-12-06. Último commit: `2b5dd86`. Lo de esta sesión (M2, costes, motor) está **sin commit**.
No se ha hecho **push**: el repositorio solo existe en local, y el usuario no lo ha pedido todavía.

## Qué quiere el usuario

Los modelos **no se van a fabricar todavía**. La idea es saber **cuánto cuesta fabricar cada uno** y
qué precisión da. Hay que priorizar la lista de materiales con precios y la incertidumbre esperada
sobre los detalles de taller (guías de montaje, plantillas).

## Dónde estamos

| Modelo | Coste estimado | U(k=2) | Estado |
|---|---|---|---|
| **M1 mínimo** | 24–44 € | ±1,5 °Bx | Terminado: CAD, motor, interfaz, montaje y documentación |
| **M2 intermedio** | completo 127–235 €; sin Peltier 99–185 € (también en COP, `modelos/tipo_cambio.json`) | ±0,10 / ±0,11 °Bx | CAD con colores, electrónica realista (placas con sus piezas, 16 cables, `electronica.json`), motor (detector + PID), escenario térmico, costes, montaje en 19 pasos, plantillas, PDF y pestañas Electrónica, Sensor y Costes en la interfaz |
| **M3 completo** | 339–954 € (1.281.000–3.606.000 COP) | ±0,02 °Bx | Motor del diseño de referencia, presupuesto de incertidumbre (`ortmk incertidumbre` sin `--diseno`, `engine/src/InstrumentBudget.cpp`), costes y CAD (`modelos/M3_completo/cad/m3_cad.py`, óptica de `ortmk geometria`, 73 piezas con el deflector; `diseno.json` de tipo «instrumento»: la interfaz lo muestra en 3D, Montaje, Electrónica, Térmico y Costes, sin Óptica/Medida). Guía de montaje en 17 pasos (`montaje.json`) y escenario térmico (`escenario_m3.json`): Peltier de 30 mm con modelo físico, mantiene 20 °C hasta 35 °C de ambiente |

Panel publicado con la comparativa (privado, del usuario): https://claude.ai/artifact/U2VHMpMW5uh3mdmaT2p8NA
Se alimenta de `modelos/comparativa/*.csv`, que se suben como archivos: si cambian los costes,
hay que volver a generarlos y subirlos.

Elecciones del usuario para el M2: presupuesto de 80–150 €, sensor de línea y Peltier. Ya tiene
Raspberry Pi, Arduino/ESP32 y una webcam, pero los costes se calculan **desde cero**, sin descontarlos.

Resultados del M2:
- El sensor va a 45,8 mm del prisma y cubre n = 1,3233–1,4841 (0–78 °Bx).
- Ruido del borde: ±0,6 px, con moteado del 3 % y granos de 3 px que cambian en cada lectura gracias
  al motor de vibración.
- Sin el motor de vibración, el moteado fijo da ±0,70 °Bx. Sin el patrón de sacarosa, ±0,25 °Bx.
  Sin las mejillas, ±0,16 °Bx.
- Peltier: con 28 °C de ambiente y consigna de 20 °C, la cara de medida queda 0,7 °C por encima de
  la NTC; con 22 °C de ambiente, 0,03 °C. La potencia eléctrica máxima es de 10 W.
- La Peltier aporta poco con sacarosa, porque la ATC del agua funciona bien. Gana importancia con
  muestras de dn/dT desconocido.

## Estructura

```
engine/        Motor en C++20 (CMake presets). CLI: ortmk optica|regla|detector|incertidumbre|termico|materiales
  include/ortmk/Design.hpp       diseno.json (exportado del CAD) → estructuras
  include/ortmk/LaserOptics.hpp  trazado del abanico, perfil en la regla, incertidumbre (GUM)
  include/ortmk/Thermal.hpp      térmico transitorio 2D (volúmenes finitos, Euler implícito, Cholesky en banda)
  include/ortmk/Design.hpp       también DetectorSpec (sensor de línea) y ControlSpec (Peltier/resistencia + PID)
  LaserOptics: simulateDetector (Monte Carlo del borde en dos pasadas, moteado fijo o variable)
  Thermal: PID con Peltier de dos caras (COP), mejillas («mejillas»), puentes 3D entre regiones separadas
  tests/test_main.cpp            31 pruebas (ctest: 4)
modelos/comun/exportar_diseno.py exportador común (detector, peltier, disipador); el del M1 lo llama
modelos/M2_intermedio/   parametros_m2.json, m2_cad.py, diseno.json, escenario_m2.json, costes.json, README.md
modelos/M3_completo/costes.json
modelos/comparativa_costes.py  costes.json → comparativa_costes.{json,md} y comparativa/*.csv (--md --csv)
modelos/M1_minimo/
  cad/parametros_m1.json   cotas
  cad/m1_cad.py            construye M1_minimo.FCStd y M1_minimo.step (colores, roles, materiales)
  cad/exportar_diseno.py   FCStd → diseno.json (secciones en y = 0, profundidad V/A, mallas 3D "solidos3d")
  montaje.json             guía de montaje en 12 pasos (la usan la interfaz y el PDF)
  fabricacion/generar_plantillas.py → plantillas_m1.pdf (montaje 1:1, regla, taladrado)
  docs/m1_minimo.tex/.pdf  documentación (12 páginas); montaje_m1.tex se genera desde montaje.json
  docs/figuras/generar_figuras_m1.py  figuras calculadas por el motor, incluidas las 3D
interfaz/      ORTMk.sln: .NET 8 + Avalonia 11.3 + CommunityToolkit.Mvvm
  ORTMk.App/MainViewModel.cs, MainWindow.axaml
  Servicios/Motor.cs (llama a ortmk), Servicios/Tema.cs (tema y acento → ~/.config/ortmk/interfaz.json)
  Vistas/Vista3D.cs (3D propio: algoritmo del pintor, corte en y ≤ 0), Escena.cs (sección 2D),
  Vistas/Comun.cs (colores por tema, abanico continuo, mapa térmico), Grafica.cs
docs/          guia_tecnica y modelo_fisico (motor general, anteriores al M1)
```

## Comandos

```bash
# Motor
cd engine && cmake --preset release && cmake --build --preset release && ctest --test-dir cmake-build-release

# CAD: con colores hace falta la GUI de FreeCAD (vale una pantalla virtual); freecadcmd construye sin colores
DISPLAY=:0 freecad modelos/M1_minimo/cad/m1_cad.py
freecadcmd modelos/M1_minimo/cad/exportar_diseno.py        # → modelos/M1_minimo/diseno.json
freecadcmd modelos/M2_intermedio/cad/m2_cad.py
ORTMK_FCSTD=modelos/M2_intermedio/cad/M2_intermedio.FCStd freecadcmd modelos/comun/exportar_diseno.py
python3 modelos/comparativa_costes.py --md --csv

# Documentación
python3 modelos/M1_minimo/docs/figuras/generar_figuras_m1.py
python3 modelos/M1_minimo/docs/generar_montaje_tex.py
cd modelos/M1_minimo/docs && pdflatex m1_minimo.tex && pdflatex m1_minimo.tex
python3 modelos/M1_minimo/fabricacion/generar_plantillas.py

# Interfaz
cd interfaz && dotnet build ORTMk.sln -c Release && dotnet run --project ORTMk.App -c Release
```

## Modelo térmico con electrónica (2026-12-05)

- `ortmk termico` incluye el calor de la electrónica (`electronica.json` → `calor_W` de cada componente,
  vía `"electronica_desde"` en el escenario), que calienta el aire junto a la óptica con
  `calentamiento_aire_K_W` (supuesto: 0,5 con deflector, 1,5 sin él, 3–4 en caja cerrada).
- Fuente `"disipador"`: resistencia térmica aletas–aire (K/W). La Peltier usa el modelo físico del
  módulo si el diseño trae `tec_imax_A`, `tec_vmax_V`, `tec_dtmax_K`; el driver pierde `r_driver_ohm`·I².
- El escenario del M2 nunca aplicaba sus temperaturas iniciales (clave `T_iniciales_C` frente a
  `T_inicial_C`); ahora se aceptan las dos.
- Resultado: el diseño anterior (disipador de 25 mm, DRV8871) se saturaba con 28 °C de ambiente. Se cambió
  a disipador de 40 mm, DRV8874 y deflector; aguanta 20 °C hasta unos 30 °C de ambiente.
- Muestras nuevas (`ortmk muestras`): glucosa, sal, agua_mar, etanol, glicerina, miel, aceite_oliva,
  aceite_girasol. Valores de tablas con 4 decimales.

## Trucos aprendidos (para no volver a tropezar)

- **Capturas de la interfaz sin pantalla.** Usar Xvfb en `:77` con `export DISPLAY=:77` (en zsh no sirve `$VAR` sin comillas para partir palabras). Para mover y pulsar, `xdotool`; para capturar, `import -window root`.
- **Cerrar la app sin cerrar la consola.** `pkill -f 'net8.0/[O]RTMk'` va **en un comando aparte**. En el mismo comando también mata la shell (sale con 144).
- **Script de FreeCAD con GUI.** Tiene que terminar con `os._exit(0)` para cerrarse solo.
- **PNG desde FreeCAD.** Salían con una vista de retraso, así que se abandonó ese camino. Las figuras 3D se hacen con matplotlib desde la malla `solidos3d`, con `computed_zorder=False` y el panel dibujado primero.
- **Expresiones del CAD.** No mezclar unidades «mm» con parámetros sin unidad. Los alias de la hoja se leen con `.lstrip("'")`.
- **Coeficientes de la sacarosa.** Usa el dn/dT y la dispersión del agua, por eso la incertidumbre añade términos a priori: ATC ±10 % y dispersión ±20 %.

## Pendientes menores del M1

- Vista 3D: quedan pequeños dientes de sierra en el borde de la pantalla y en el soporte del láser. Vienen de ordenar por profundidad cara a cara (algoritmo del pintor). Si molestan, la solución es un z-buffer o dibujar las piezas ordenadas.
- El modelo térmico no incluye el panel ni los tacos de MDF (se tratan como aislantes; está documentado).

## Siguientes pasos posibles

- Interfaz: con el M2, las pestañas Óptica y Medida aún hablan de «regla» y «pantalla» en algunos
  textos. En el diagrama de bloques, los nombres largos se salen de la caja.
- M3: la óptica y la incertidumbre usan el instrumento por defecto del motor (del que sale el CAD con
  `ortmk geometria`), no su `diseno.json`; el térmico sí usa el `diseno.json`. PDF: `modelos/M3_completo/docs/m3_completo.pdf` (generar_figuras_m3.py + pdflatex).
- El catálogo de vidrios solo tiene coeficientes térmicos del N-BK7. El presupuesto del M3 acota el
  dn/dT del N-SF11 a ±5·10⁻⁶/K (pesa poco: 2·10⁻⁷). No se pudieron leer las constantes de Schott
  (el PDF del catálogo que se encontró es una imagen); si se consiguen, añadirlas en
  `engine/src/Optics.cpp`.
- Precios: son estimaciones de tiendas online y catálogos (2026-12). Si el usuario quiere más
  precisión, pedir presupuestos reales del prisma N-SF11 a medida y del mecanizado del M3, que son
  las partidas más inciertas.

## Trucos de esta sesión

- **FreeCAD con colores sin abrir ventanas:** `Xvfb :77 &` y `DISPLAY=:77 freecad script.py`.
- **Vistas 3D de un diseño:** `modelos/comun/figuras3d.py` (`dibujar3d`), compartido por las figuras.

- **Artefactos del corte 2D.** Una pieza partida por un hueco pasante (la placa con el pocillo) no
  tiene conexión en la sección: por eso están los puentes 3D, que vienen activados por defecto. Al
  activarlos, el tiempo del M1 pasó de 104 s a 110 s. La vaina de la NTC no debe pasar por debajo
  de la Peltier.
- **El borde con láser no es un escalón.** La reflectancia de Fresnel sube a lo largo de unos 100 px
  antes de θc. Un solo máximo del gradiente se confunde con el moteado; de ahí las dos pasadas.
- **En zsh `for x in "a b"` no parte palabras.** Para barridos de parámetros, mejor un bucle en Python.

Convenciones:
- Todo en español.
- Los commits terminan con `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- No hacer push sin que el usuario lo pida.
