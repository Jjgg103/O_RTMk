# Cómo continuar en la siguiente sesión

Estado al 2026-12-07, al final de la sexta sesión. Remoto: https://github.com/Jjgg103/O_RTMk (privado), rama
`main` con seguimiento de `origin/main`. La cuarta sesión está en `f01a85f` y `9e8a16a`; la quinta, en `ae28f7d` y
`e8a8b49`; la sexta, en `e1ca638` (scripts del video) y `fd69a52` (botón «Animation»), las dos subidas, y en el
commit de este archivo.

Hecho en la séptima sesión (el usuario dijo que en Windows «algunas ventanas son prácticamente líneas rectas» y
pidió que se viera como en Linux; la primera vez el PC se quedó sin memoria y reinició):
- Óptica y Térmico: filas de gráficas en proporción (antes 220/215 px fijos, que con escalado de Windows dejaban la
  vista en una línea). La ventana se maximiza si 1440×920 no cabe (`AjustarAPantalla`) y tiene tamaño mínimo.
- DejaVu Sans y Sans Mono dentro del programa (`Assets/Fuentes/`, fuente por defecto en `Program.cs`): en Windows
  las gráficas salían con Segoe UI y lo monoespaciado con Consolas.
- Probado con Wine a 1920×1080 y 144 ppp (150 %): igual que Linux. No probado en un Windows real.
- `/tmp` es tmpfs (RAM): `empaquetar_windows.sh` trabaja ahora en `~/.cache/ortmk/` con 4 hilos (`HILOS`) y un solo
  proceso de dotnet; el prefijo de Wine está en `~/.cache/ortmk/wineprefix`. Procesos pesados con
  `systemd-run --user --scope -p MemoryMax=…`, uno a la vez.

Hecho en la sexta sesión (el usuario pidió los videos de cada modelo en Montaje: un botón «Animation» que los
muestre y que, al acabar, en vez de cortar de golpe, oscurezca la pantalla y vuelva a aclararse ya en Montaje):
- **Videos de vista explosionada** (`docs/video/`, commit `e1ca638`): `generar.py [modelos…]` los renderiza con
  Blender (`plan.py` línea de tiempo, giros, cámara y etiquetas; `escena.py` Blender; `componer.py` etiquetas con
  Inter; `codificar.py` MP4 H.264). Salen a `../O_RTMk_videos/<carpeta del modelo>.mp4`, fuera del repositorio
  (~280 MB): M1 79 s, M2 166 s, M2 sin Peltier 123 s, M3 154 s, ultra 166 s; 1920×1080 a 30 fps. Estos scripts se
  escribieron antes de esta sesión y no los revisé: solo los subí.
- **Botón «▶ Animation»** en Montaje (arriba de la vista 3D, `fd69a52`): el video ocupa toda la ventana
  (`Vistas/ReproductorVideo.cs`, barra con pausa, avance, tiempo y «Cerrar ✕»; Esc cierra, espacio pausa). Entrada:
  fundido a negro 0,5 s y video 0,6 s. Salida (al acabar o al cerrar): el video se oscurece 1,6 s, negro 0,3 s y
  Montaje vuelve en 1,2 s (`Cortina` en `MainWindow.axaml`, `Fundido()` en `MainWindow.axaml.cs`). Sin video del
  modelo, el botón sale desactivado con la explicación en su ayuda.
- **Decodificación con FFmpeg 8** (`Servicios/Video.cs`, NuGet `FFmpeg.AutoGen` 8.1.0): en Linux, las bibliotecas
  del sistema (libavcodec.so.62, ya instaladas); en Windows, las DLL de `ffmpeg\` junto a `ORTMk.exe`
  (`ORTMK_FFMPEG` cambia la carpeta). Tres mapas de bits que se turnan; decodifica ~600 fps a 1080p. Sin FFmpeg,
  abre el MP4 con el reproductor del sistema (sin fundido). Busca los videos en `ORTMK_VIDEOS`, `videos/` del
  proyecto y `../O_RTMk_videos`.
- **Paquete de Windows** rehecho (`../O_RTMk_windows.zip`, ahora 385 MB): lleva `ffmpeg/` (avcodec-62, avformat-62,
  avutil-60, swscale-9, swresample-6 de la compilación LGPL de BtbN 8.1, descargada una vez a
  `~/.cache/ortmk/ffmpeg-win64-8.1.zip`, con su licencia) y `videos/`. `ORTMK_SIN_VIDEOS=1` los deja fuera (~90 MB).
- Probado en Xvfb :77: entrada, M3, pausa, Esc y final natural del M1 en Linux; con Wine, el paquete reproduce y
  cierra con «Cerrar». No probado en un Windows real.

Hecho en la quinta sesión (el usuario pidió «genera un ejecutable para Windows» y luego comprobar que funcionan
todos los modelos y funciones, sin lo que necesita otros programas):
- **Paquete para Windows** en `../O_RTMk_windows.zip` (fuera del repositorio, ~50 MB; desde la sexta sesión, 385 MB con FFmpeg y videos): `ORTMk.exe` (interfaz
  win-x64 de un solo archivo con .NET dentro, 94 MB), `engine/cmake-build-release/ortmk.exe` (motor con MinGW,
  enlazado estático: solo KERNEL32 y msvcrt), `modelos/`, `docs/`, `LEEME_WINDOWS.txt` y `ORTMk sin OpenGL.bat`.
  Se rehace con `./empaquetar_windows.sh` (toma modelos/ y docs/ del último commit). El usuario instaló
  `g++-mingw-w64-x86-64-win32` para esto.
- **Probado con Wine** (no en un Windows real): las 40 pruebas del motor pasan; las 30 órdenes que usa la interfaz
  (5 modelos) dan lo mismo que en Linux (23 idénticas; incertidumbre y detector de los M3 difieren en la 7.ª
  cifra por la libm de Windows dentro del Monte Carlo). En la interfaz se recorrieron todas las pestañas de los
  cinco modelos y se pulsaron todos los botones de cálculo: todo bien. No se probó FreeCAD ni Python.
- **Con Wine sin GPU, OpenGL cuelga la ventana** en «Iniciando…»: con `ORTMK_3D=pintor` va bien. En Windows con
  tarjeta gráfica (ANGLE/Direct3D) no debería pasar, pero no está comprobado; por eso va el `.bat` de reserva.
- Arreglos (`ae28f7d`): la salida del motor se lee como UTF-8 (en Windows salía «disoluciÃ³n»); al cambiar de
  modelo se borran los resultados de Térmico y Medida del anterior; si la pestaña elegida se oculta (el ultra no
  tiene Térmico) se pasa a la primera visible; la nota de Costes ya no cita el Decreto 1474.
- Visto y no arreglado: `ortmk termico` con el diseño del ultra y un escenario vacío falla («cannot create
  std::vector larger than max_size()»), también en Linux. Desde la interfaz no se llega (el ultra no tiene
  piezas en la sección, así que no hay pestaña Térmico), pero debería dar un mensaje claro.

Hecho en la segunda sesión:
- Vista 3D en la tarjeta gráfica (OpenGL), con el dibujo antiguo como reserva (`70c1c79`).
- Simulación del sensor del M3 sobre la óptica de su CAD (`1f31e13`).
- dn/dT del N-SF11 de Schott, coste comprando desde Colombia, solicitud de presupuesto del prisma y la
  montura, y detalles de la interfaz: barra superior, textos de sensor en el M2, diagrama (`cc9453d`).
- Pestaña Óptica del M3 y pestaña Comparar con refractómetros comerciales en los tres modelos (`81f1a86`).

Hecho en la tercera sesión:
- **M3 ultra** (`modelos/M3_ultra/`, ver su `README.md`): celda de cilindros concéntricos (muestra
  dentro, nitrógeno en el hueco), Peltier sin ventilador + láser de 808 nm, MS5837 + piezoeléctricos,
  FPGA Cmod A7 en protoboard cargada con UFBR, programa de adquisición con IA (Claude por API), CAD
  compacto (110 piezas, caja 107 × 124 × 137 mm), electrónica, montaje (14 pasos) y costes.
- Motor: comando `ortmk celda` (térmico axisimétrico de la celda, PID láser/Peltier, presión de la
  muestra encerrada, piezoeléctricos, serpentín) y términos de presión en `incertidumbre`
  (`--barometro`, `--celda-cerrada`, `--sobrepresion`, `--sensor-presion`, `--u-patrones`). 39 pruebas.
- BME280 en el M2 y el M3 (electrónica, costes, `--barometro` en las figuras); PDF regenerados.
- Interfaz: modelo «M3 ultra», pestaña Celda (solo si hay `celda.json`), U con 3 decimales en Costes.
- Interfaz: desplegable de muestras (`Vistas/SelectorMuestra.cs`) en Óptica, Térmico, Sensor, Celda y
  Medida (incertidumbre). Lee el catálogo de `ortmk muestras --json` (con copia fija si el motor falla),
  añade «aire» y «otra: índice nD20 dado» (`n:<nD>`), y compone la cadena del motor («etanol:12»).
- Artículo `docs/articulo/articulo_ortmk.pdf` (17 págs.): fundamento teórico (ángulo crítico, materiales,
  Abbe, Fresnel, temperatura, presión), los cuatro modelos, cadena de medida, térmico y celda, GUM,
  arquitectura y coste frente a precisión. Figuras propias con `docs/articulo/figuras/generar_figuras_articulo.py`
  (~45 s); las demás las toma de `docs/figuras` y `modelos/*/docs/figuras` (`\graphicspath`).

Hecho en la cuarta sesión (el usuario pidió «agrega el M2 sin Peltier y, antes de los pendientes,
arregla los errores menores»):
- **M2 sin Peltier** como modelo propio (`modelos/M2_sin_peltier/`): `cad/m2sp_cad.py` ejecuta el
  script del M2 con `parametros_m2_sin_peltier.json` («con_peltier»: false) y su `electronica.json`
  (11 cables, todo por USB); diseno.json, escenario térmico (la placa sigue a la sala; medida en 135 s),
  costes (104–200 €, típico 152 €), montaje (16 pasos), plantillas y README. Sin PDF propio: el del M2
  lo trata en la tabla de sensibilidad. Ya no hay «variantes» en `M2_intermedio/costes.json`.
  Aparece en el selector de la interfaz, en Comparar y en la comparativa de costes.
- `m2_cad.py`: las rutas de los cables se eligen por el campo «ruta» de `electronica.json`. Arregla un
  fallo que ya estaba: el cable del BME280 no tenía ruta y el CAD del M2 no se podía reconstruir. El
  M3 tenía el mismo fallo; ahora el BME280 va sobre la placa del driver del LED (cable 16 a PB8/PB9).
- **Errores menores, todos resueltos:**
  - Comparar: texto de las filas con color en negro (`Border.marcada TextBlock`, peso medio).
  - Óptica: el abanico toma el color de la longitud de onda (`Estilo.Espectro`): ámbar en el M3,
    rojo en el M1/M2.
  - Térmico: las piezas fuera de la sección que la tocan (panel y tacos de DM, tapa, soportes) entran
    como **anclajes**: nudo con masa, contacto y pérdida al aire (`Design::anchors`, «anclajes» en
    diseno.json, `--sin-anclajes`). Cambian poco: el M3 a 38 °C sube a 22,2 °C (antes 21,4).
  - Óptica del M3 desde el CAD: `guardar()` guarda la colocación nominal de cada pieza
    (`OrtmkColocacionNominal`); el exportador (`optica_del_cad`) pasa lo que se haya movido la lente,
    el sensor o el LED al instrumento y lo apunta en «optica_cad». Probado: sensor 0,5 mm en su fila →
    borde −62,5 px; 1 mm fuera de foco → borde de 44 a 53 px. Vale también para el M3 ultra.
- CAD del M2, del M3 y del ultra reconstruidos; figuras y PDF del M2, del M3 y del artículo regenerados.
- Segunda parte (el usuario pidió «haz el commit y el push y continúa los pendientes»):
  - **PDF del M3 ultra** (`modelos/M3_ultra/docs/m3_ultra.pdf`, 16 págs.) con su generador
    `docs/figuras/generar_figuras_ultra.py` (~3 min: celda, barrido y dos adquisiciones simuladas).
  - **Solicitud de presupuesto del ultra** (`M3_ultra/fabricacion/solicitud_presupuesto.md`): prisma de
    14 mm, ventanas de zafiro y celda torneada (cotas de `celda.json` y del CAD).
  - Las ventanas de zafiro del ultra son 4 (luz y los dos láseres), no 2: el ultra pasa a 802–2.218 €
    (típico 1.510 €).
  - **Coste en Colombia por origen** (`importacion_colombia.json` → «origenes» y «pedidos»): el Decreto
    1474 de 2025 (umbral de IVA de 50 USD) cayó (Auto 082 de 29-01-2026, Sentencia C-079 de 2026). Rige el
    art. 428 j: sin IVA hasta 200 USD solo desde EE. UU. (TLC); China y la UE pagan IVA desde el primer
    dólar. Envío: EE. UU. por casillero 8–20 USD (3–4 USD/lb), China 5–30, UE 15–40 (estos dos, supuestos).
    Lo de AliExpress pasa a ser un pedido de China (antes contaba como local).
  - **Panel publicado** al día: cinco modelos, columna «comprando desde Colombia» en las tarjetas,
    gráfico con el M2 sin Peltier y el ultra, sin la columna de variantes. Nadie lo ha abierto desde el
    cambio, así que su comprobación automática no ha corrido.

Decisiones del ultra que tomé yo (el usuario dijo «cualquiera está bien»; ver memoria
`elegir-por-defecto-sin-preguntar`): Cmod A7-35T; Peltier 1,5 K bajo la consigna + láser para el
ajuste fino (un láser solo calienta); MS5837 para la presión estática (los piezos solo ven
transitorios); IA = Claude Opus 5.5 por API desde el PC. **UFBR** es la herramienta del usuario
(`~/VHDL_learn/VHDLLearn`, `./ufbr`): «cargar cualquier programa en cualquier FPGA».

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
| **M2 completo** | 130–245 € (491.000–926.000 COP) | 188 € | ±0,10 °Bx | Terminado: CAD (75 piezas, electrónica con cables), motor (detector + PID + térmico con electrónica), montaje (19 pasos), plantillas, PDF (12 págs.) |
| **M2 sin Peltier** | 104–200 € (393.000–756.000 COP) | 152 € | ±0,11 °Bx | CAD (51 sólidos, comparte el script del M2), térmico (medida en 135 s), montaje (16 pasos), plantillas, costes; sin PDF |
| **M3 completo** | 342–964 € (1.293.000–3.644.000 COP) | 653 € | ±0,02 °Bx | Terminado: CAD (77 piezas), sensor e incertidumbre sobre la óptica de su CAD, térmico con electrónica, montaje (17 pasos), PDF (14 págs.) |
| **M3 ultra** | 802–2.218 € (3.032.000–8.384.000 COP) | 1.510 € | ±0,008 °Bx | Hecho, con PDF (16 págs.): celda (`ortmk celda`), FPGA (GHDL + bitstream), adquisición con IA (probada en simulado), CAD (110 piezas), electrónica, montaje (14 pasos), costes |

Comprando desde Colombia (`modelos/importacion_colombia.json`): M1 146.000–320.000, M2 562.000–1.207.000,
M2 sin Peltier 471.000–1.048.000, M3 1.265.000–4.136.000, ultra 2.968.000–9.160.000 COP. Es un orden de
magnitud: precio sin IVA europeo + envío según el origen + IVA 19 % (EE. UU. solo > 200 USD; China y UE
siempre) + arancel 0–10 % (> 200 USD, supuesto). Lo local (ferretería, tienda de electrónica, mecanizado), al precio convertido.

Todos los modelos tienen pestañas en la interfaz (selector «Modelo» arriba a la izquierda):
- M1, M2 y M2 sin Peltier: Diseño CAD, Montaje, Óptica, Térmico, Medida (+ Electrónica, Sensor y Costes en el M2).
- M3: Diseño CAD, Montaje, Electrónica, Sensor (con selector del método del borde), Óptica (`ortmk optica`
  con un diseño de instrumento: rayos LED → prisma → lente → sensor, potencia por Fresnel, irradiancia y
  cociente por píxel), Térmico, Comparar y Costes. Medida (regla) es solo del M1.
- Todos los modelos: pestaña Comparar (`modelos/comparacion_refractometros.json`): el modelo frente a un
  refractómetro manual óptico con ATC, uno digital de bolsillo o uno de Abbe. Verde = ventaja, rojo =
  desventaja, sin color = igual (tolerancias por criterio en el JSON; `Modelos/Comparacion.cs`). Los
  valores comerciales son típicos de catálogo y los precios, aproximados. Tiempos por medida de los
  modelos: `ortmk termico … --json` → medida.t_error_brix_menor_0_1_s (M1 99 s, M2 70 s, M2 sin
  Peltier 135 s, M3 27 s; con sacarosa:12 del escenario, M2 75 s y M3 28,5 s).
  Los valores de los modelos están escritos a mano en el JSON: si cambian costes, U, rango o tiempos,
  hay que actualizarlos allí. Frente al manual estándar: M1 3 verdes / 7 rojas / 4 iguales; M3 8 / 4 / 2.
  El M2 sin Peltier tiene su propia entrada.

Panel publicado con la comparativa de costes (privado, del usuario):
https://claude.ai/artifact/U2VHMpMW5uh3mdmaT2p8NA (slug `dadbeac1-f9f2-4ee3-b346-bfe8c10dcdaf`, tipo «Data»).
Su página está en `files/index.html` de su base de datos y se alimenta de `modelos/comparativa/*.csv`.
Si cambian los costes: `python3 modelos/comparativa_costes.py --md --csv`, subir los CSV con
`upload_asset` y apuntar `datasets/<nombre>.source.url` al nuevo blob con `db_write` («update» con
`ifVersion` y `updated.at`). Versiones: modelos v8, partidas v6, sensibilidad_m2 v3, página v12.

## Resultados clave

**Térmico** (`ortmk termico`, 28 °C de ambiente, muestra de nevera, consigna 20 °C):

| | M2 | M3 |
|---|---|---|
| Peltier | 20 mm, DRV8874, disipador 40 mm (2 K/W) | 30 mm / 71 pares (5 A, 8,6 V), DRV8874, disipador 40 mm |
| Cara de medida − sensor | 0,77 °C | 0,04 °C |
| Eficiencia Peltier | 2,9 | 7,2 |
| Disipador | 33,7 °C | 30,9 °C |
| Consumo total | 3,5 W (0,29 A a 12 V) | 1,9 W (0,16 A) |
| Límite sin saturar | ~30 °C de ambiente | ~35 °C (a 38 °C sube a 22,2 °C) |

- El calentamiento del aire por la electrónica (`calentamiento_aire_K_W`: 0,5 con deflector, 1,5
  sin él, 3–4 en caja cerrada) es un **supuesto**, no cálculo. Está dicho en los PDF.
- El M2 antiguo (disipador 25 mm, DRV8871) se saturaba a 28 °C; por eso se cambió.

**M2:** sensor a 45,8 mm del prisma, n = 1,3233–1,4841 (0–78 °Bx); ruido del borde ±0,6 px. Sin
motor de vibración ±0,70 °Bx; sin patrón de sacarosa ±0,25; sin mejillas ±0,16.

**M3, sensor** (`ortmk detector --diseno modelos/M3_completo/diseno.json`, sacarosa:20, 16 lecturas):
método modelo ±0,023 px, σ(n) = 1,8·10⁻⁶, sin sesgo, 20,000 ± 0,001 °Bx; gradiente sesgo −4,1 px y
σ(n) = 1,1·10⁻⁵; umbral −11,4 px y 1,4·10⁻⁵. Señal junto al borde ~70.000 e⁻, SNR 261 por lectura.

**M3, óptica** (`ortmk optica --diseno modelos/M3_completo/diseno.json`, sacarosa:20): borde en el píxel
976 (7,8 mm del sensor), 7,9·10⁻⁵ de índice por píxel (≈ 0,057 °Bx), transición 10–90 % de 44 px, el
sensor cubre θ = 46,1–60,3° (n = 1,285–1,551), el 20 % de la luz pasa a la muestra. El LED, la lente y el
sensor se dibujan con la colocación de `computeLayout` sobre el instrumento exportado, que ya recoge lo que
se haya movido en el CAD.

**M3:** n = 1,30–1,54 (píxeles 182–3465). Incertidumbre repartida: calibración, ruido, termómetro,
gradiente y filtro aportan 5–7·10⁻⁶ cada uno (u = 1,36·10⁻⁵). El método de borde «modelo» es el
único sin error sistemático (7·10⁻⁶ frente a 3·10⁻⁴ del gradiente).

**Muestras** (`ortmk muestras`): agua, sacarosa, glucosa, sal, agua_mar, etanol, glicerina, miel,
aceite_oliva, aceite_girasol. Con el M2 a 23 °C, etanol y miel dejan unas décimas de error (la ATC
es la del agua); el M3 mide a 20 °C y no lo tiene.

## Estructura

```
engine/                        Motor C++20 (CMake presets). 40 pruebas en tests/test_main.cpp
  include/ortmk/Design.hpp       diseno.json → estructuras (DetectorSpec, ControlSpec con datos tec_*)
  include/ortmk/LaserOptics.hpp  abanico láser, regla, detector Monte Carlo (M1, M2)
  include/ortmk/Thermal.hpp      térmico 2D: PID, Peltier física, disipador, electrónica, mejillas, puentes 3D,
                                 anclajes (piezas fuera de la sección que la tocan)
  include/ortmk/InstrumentBudget.hpp  presupuesto de incertidumbre del M3 y simulateInstrumentDetector (sensor)
  include/ortmk/Sample.hpp       catálogo de muestras (tablas + propiedades térmicas)
  apps/ortmk_cli.cpp             CLI `ortmk` (ver `ortmk ayuda`). Con un diseño de instrumento (M3),
                                 optica, detector e incertidumbre van a cmdOpticsInstrument,
                                 cmdDetectorInstrument y el presupuesto del instrumento
  cmake/mingw-w64.cmake          compilación cruzada para Windows (cmake-build-win/ortmk.exe)
modelos/
  tipo_cambio.json               EUR → COP
  importacion_colombia.json      supuestos del coste comprando desde Colombia
  comparacion_refractometros.json  pestaña Comparar: criterios, refractómetros comerciales y valores de cada modelo
  comparativa_costes.py          costes.json → comparativa_costes.{json,md}, comparativa/*.csv
  comun/                         exportar_diseno.py (anclajes, óptica movida en el CAD), cad_comun.py (placas,
                                 cables, choques, colocación nominal), figuras3d.py
  M1_minimo/                     cad/, diseno.json, montaje.json, fabricacion/, docs/m1_minimo.pdf
  M2_intermedio/                 cad/m2_cad.py, diseno.json, electronica.json, escenario_m2.json, costes.json,
                                 montaje.json, fabricacion/plantillas_m2.pdf, docs/m2_intermedio.pdf
  M2_sin_peltier/                cad/m2sp_cad.py (llama al de M2), parametros, diseno.json, electronica.json,
                                 escenario_m2_sin_peltier.json, costes.json, montaje.json, fabricacion/
  M3_completo/                   cad/m3_cad.py (+ geometria_m3.json del motor), diseno.json, electronica.json,
                                 escenario_m3.json, costes.json, montaje.json, docs/m3_completo.pdf
  M3_ultra/                      instrumento.json, celda.json, cad/ultra_cad.py, diseno.json, fpga/ (VHDL,
                                 banco de pruebas, placa para UFBR), pc/adquisicion_ia.py, electronica.json,
                                 montaje.json, costes.json, README.md
interfaz/                      .NET 8 + Avalonia 11.3. MainViewModel.cs (+ .M2.cs: electrónica, sensor,
                               costes, escenario del modelo), MainWindow.axaml, Servicios/Motor.cs
                               Vistas/Vista3D.cs (cámara, selección, superposición) + LienzoGL.cs (OpenGL)
                               + Vista3D.Pintor.cs (reserva sin OpenGL); Vistas/Escena.cs (plano 2D de
                               Óptica, también el LED, la lente y el sensor del M3); Modelos/Comparacion.cs;
                               Servicios/Video.cs (FFmpeg) + Vistas/ReproductorVideo.cs (botón «Animation»)
  windows/                     LEEME_WINDOWS.txt y «ORTMk sin OpenGL.bat» (van al .zip)
empaquetar_windows.sh          paquete para Windows → ../O_RTMk_windows.zip (con ffmpeg/ y videos/)
docs/video/                    videos de vista explosionada con Blender → ../O_RTMk_videos/*.mp4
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
python3 docs/articulo/figuras/generar_figuras_articulo.py             # ~45 s; luego pdflatex ×2 en docs/articulo/
python3 modelos/M3_ultra/docs/figuras/generar_figuras_ultra.py        # ~3 min; luego pdflatex ×2 en M3_ultra/docs/
python3 modelos/M2_intermedio/fabricacion/generar_plantillas_m2.py [modelos/M2_sin_peltier]
DISPLAY=:77 freecad modelos/M2_sin_peltier/cad/m2sp_cad.py              # luego exportar con su FCStd

# M3 ultra
$B celda --celda modelos/M3_ultra/celda.json                            # ~45 s
DISPLAY=:77 freecad modelos/M3_ultra/cad/ultra_cad.py                   # luego exportar como arriba
export UFBR_DATA=modelos/M3_ultra/fpga/placa
~/VHDL_learn/VHDLLearn/ufbr build modelos/M3_ultra/fpga/ortmk_ultra.vhd --board digilent-cmod-a7-35-dip
python3 modelos/M3_ultra/pc/adquisicion_ia.py --simulado sacarosa:20 --sin-ia --evento-burbuja

# Interfaz
cd interfaz && dotnet build ORTMk.sln -c Release
DISPLAY=:0 interfaz/ORTMk.App/bin/Release/net8.0/ORTMk          # en la pantalla del usuario

# Videos de Montaje (Blender; se puede interrumpir y relanzar)
python3 docs/video/generar.py [M3_completo ...]                  # → ../O_RTMk_videos/<modelo>.mp4

# Windows (hacer commit antes: modelos/ y docs/ salen de git archive HEAD)
./empaquetar_windows.sh                                          # → ../O_RTMk_windows.zip (~30 s; 385 MB)
ORTMK_SIN_VIDEOS=1 ./empaquetar_windows.sh                       # sin los MP4 (~90 MB)
#   solo el motor: cmake -S engine -B engine/cmake-build-win -DCMAKE_TOOLCHAIN_FILE=engine/cmake/mingw-w64.cmake
# Probar con Wine (prefijo propio en el scratchpad; interfaz con el pintor, sin OpenGL)
WINEDEBUG=-all WINEPREFIX=<scratchpad>/wineprefix wine engine/cmake-build-win/ortmk_tests.exe
cd <paquete>/O_RTMk && DISPLAY=:77 WINEDEBUG=-all WINEPREFIX=<scratchpad>/wineprefix ORTMK_3D=pintor wine ORTMk.exe
```

## Siguientes pasos posibles

- **M3 ultra:**
  - probar `pc/adquisicion_ia.py` contra la API real: hace falta `ant auth login` o `ANTHROPIC_API_KEY`, y así se mediría el coste real por medida, que ahora es una estimación;
  - enviar `fabricacion/solicitud_presupuesto.md` a talleres (celda, prisma de 14 mm, ventanas);
  - ajustar los PID y la conversión de los termistores de la FPGA con el hardware.
- **M3 ultra, FPGA:** la tarjeta propia `fpga/placa/` (pines DIP) existe porque el catálogo de LiteX
  no los trae. Mejoras posibles para UFBR: que `ufbr import` reconozca «## GPIO Pins» y los nombres
  `uart_*_in/_out` del XDC de Digilent. El chipdb del xc7a35t se descargó a `~/.apio/packages/openxc7/chipdb/`.

- **Windows:** probar el `.zip` en un Windows real (sobre todo la vista 3D con OpenGL, que con Wine sin GPU
  colgaba); que `ortmk termico` dé un mensaje claro en vez de «vector larger than max_size()» cuando el diseño
  no tiene piezas en la sección (ultra).
- **Videos:** si cambia un CAD, rehacer su video con `docs/video/generar.py` y volver a empaquetar. El paquete
  pesa 385 MB por los MP4; si estorba, se podrían recodificar más ligeros (720p o CRF más alto) o descargarlos
  aparte. No hay avance arrastrable en el reproductor (solo pausa): se haría con `av_seek_frame`.

- **Precios reales:** enviar `modelos/M3_completo/fabricacion/solicitud_presupuesto.md` a talleres
  (prisma N-SF11 y montura) y poner las respuestas en `M3_completo/costes.json`. Referencia: un prisma
  recto de catálogo de N-SF11 de 10 mm cuesta ~164 USD en Edmund. Después, regenerar la comparativa y
  actualizar el precio del M3 en `comparacion_refractometros.json`.
- **Coste en Colombia:** falta la tarifa de las subpartidas (9002.90 prismas, 9027 refractómetros; el arancel
  0–10 % sigue siendo un supuesto), el envío real desde China y la UE (cotizar con LCSC y una tienda
  europea) y confirmar si el acuerdo UE–Colombia exime de IVA los envíos pequeños.
- **Panel publicado:** se podría añadir la comparación con los refractómetros comerciales.
- **Comparar:** precios de los comerciales con una fuente concreta (ahora son aproximados, sobre todo el
  manual genérico de 15–40 €); quizá precios en Colombia (Mercado Libre) para compararlos con la columna
  de Colombia; llevar la tabla a los PDF de cada modelo.
- **M2 sin Peltier:** si hiciera falta, un PDF propio (ahora lo trata el del M2).
- **Óptica movida en el CAD:** el exportador avisa, pero no modela, una lente desplazada de lado o un
  sensor inclinado; la interfaz no enseña todavía los avisos de «optica_cad».

## Trucos aprendidos

- **Vista 3D:** OpenGL a través de `OpenGlControlBase`; las funciones de GL se cargan con
  `GetProcAddress` (punteros `delegate* unmanaged`). En Xvfb, Avalonia rechaza llvmpipe y la vista pasa
  al pintor; `ORTMK_GL_SOFTWARE=1` lo admite para probar. `ORTMK_TRAZA=1` escribe fps y ms por
  fotograma en la consola. M2 arrastrando: pintor < 10 fps, OpenGL por software 24 fps.
- **Wine:** la ventana de la interfaz sale en (0,0) de :77 a 1600×1000; combo «Modelo» en (156,54) y, abierto,
  M1 y = 88, M2 117, M2 sin Peltier 146, M3 175, ultra 204. Pestañas en y = 106, o 138 cuando la barra se parte
  en dos filas (M2 y ultra). El panel izquierdo de Térmico se desplaza con la rueda (`xdotool click 5`) para
  llegar a «Simular». Rutas de Linux en Wine: `Z:\…`. `wineserver` no está en el PATH: cerrar por PID.
- **Leer la salida de procesos en .NET:** fijar `StandardOutputEncoding = UTF8`; si no, en Windows usa la
  página de códigos de la consola.
- **pkill con un patrón que aparece en la propia orden** mata la shell (código 144): buscar el PID y matarlo
  aparte. Para no cerrar la copia del usuario, mirar `DISPLAY` en `/proc/<pid>/environ`.
- **Ventana en :77:** buscarla con `xdotool search --name refract` (el título es «O_RTMk — refractómetro
  casero (…)»). Combo «Modelo» en (152,34); M2 en (147,88), M3 en (147,117); pestañas en y = 86.

- **Combo «Modelo» con el ultra:** la barra se parte en dos filas; las pestañas bajan a y = 117 y el
  ultra está en (160,156) con el combo abierto. La simulación de la celda tarda ~47 s.
- **GHDL:** usar `--workdir` en el scratchpad para no dejar `work-obj08.cf` en el proyecto; `-e -o` no
  funciona en esta instalación, usar `ghdl -r`.
- **Interfaz sin pantalla:** Xvfb en `:77`, `export DISPLAY=:77`, `xdotool` para pulsar e
  `import -window root` para capturar. Tras crear archivos nuevos de un modelo, pulsar «Recargar».
- **Cerrar mi copia de la app:** `pkill -f 'net8.0/[O]RTMk'` mata **también la del usuario**. Mejor
  buscar el PID de la copia en `:77` y matar solo ese. Siempre en un comando aparte (si no, mata la shell).
- **FreeCAD con GUI:** el script debe terminar con `os._exit(0)`. Las figuras 3D se hacen con
  matplotlib desde `solidos3d` (`modelos/comun/figuras3d.py`), no con capturas de FreeCAD.
- **`ortmk medir`** hace siempre una sola lectura y no calibra (no admite `--lecturas`): su error en `n`
  es de ~10⁻⁵. Para la repetibilidad de 16 lecturas, `repetibilidad` o `incertidumbre`.
- **Exportar a otro sitio:** la variable es `ORTMK_DISENO` (no `ORTMK_SALIDA`); sin ella escribe en
  `<carpeta del CAD>/../diseno.json`.
- **Un CAD con GUI que falla** deja FreeCAD abierto en :77 («Exception while processing file»): matar
  ese proceso y mirar el error ejecutando el script con `freecadcmd`.
- **CAD:** no mezclar «mm» con parámetros sin unidad en expresiones; los alias se leen con `.lstrip("'")`.
  Las piezas nuevas pueden chocar con cables o tubos: el script avisa «se solapan» y hay que recortar.
- **Térmico:** el índice 2 de `thermalCatalog` debe seguir siendo el agua (añadir materiales al final).
  Subir el límite de potencia del PID no siempre ayuda: más corriente en la Peltier puede enfriar menos.
  Una pieza partida por un hueco pasante no tiene conexión en la sección: para eso están los puentes 3D.
- **Sacarosa y otras muestras:** heredan dispersión y dn/dT del agua; la incertidumbre añade
  términos a priori (ATC ±10 %, dispersión ±20 %).
- **dn/dT de Schott:** la fórmula da Δn absoluto; el motor usa un aire fijo (Ciddor estándar) para todos
  los índices, así que aplicarlo tal cual es coherente. El N-SF11 tiene dn/dT ≈ 0,09·10⁻⁶/K a 589 nm y
  20 °C (casi nulo).
- **Láser:** el borde no es un escalón (Fresnel sube durante ~100 px antes de θc); por eso el detector
  hace dos pasadas.
- **LaTeX:** Unicode como Ω, ⁻⁵ o ‰ hay que traducirlo (función `tex()` de los generadores).
- **zsh:** `for x in "a b"` no parte palabras; para barridos, un bucle en Python.
- **Video en Avalonia:** no trae reproductor. `WriteableBitmap.Lock()` desde el hilo del decodificador y
  `Image.Source` en el hilo de la interfaz; con tres mapas que se turnan nunca se escribe el que está en pantalla.
  `sws_scale` de FFmpeg.AutoGen 8 recibe arrays (`fr->data.ToArray()`), no `byte_ptr4`.
- **Fuente Inter de la interfaz:** no tiene ⏸ ni ▶ de reproductor (salen como cuadrados): iconos con `PathIcon`.
- **Fundidos:** la cortina negra (`Border` con opacidad) tiene que ocultarse al llegar a 0, si no tapa los clics.
- **Pruebas en Xvfb:** en esta sesión Xvfb no arrancó con `&` dentro de un subshell; sí con `run_in_background`.
  Con Wine la ventana sale igual que en Linux: Montaje (225,104) y «Animation» (530,148); en Linux, «Animation»
  en (536,128). «Cerrar ✕» del video en (1395,926).
- **Python y CRLF:** `open().read()`/`write()` convierte los CRLF de `LEEME_WINDOWS.txt` en LF; restaurar con
  `sed -i 's/$/\r/'`.

## Convenciones

- Todo en español.
- Los commits terminan con `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- No hacer push sin que el usuario lo pida (lo pidió el 2026-12-06, tres veces; cada push necesita su permiso).
- Al terminar una sesión, el usuario pide actualizar este archivo para la siguiente.
