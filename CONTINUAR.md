# Cómo continuar en la siguiente sesión

Estado al 2026-12-05. Último commit: `0ba17b8` («M1 mínimo: CAD en color, interfaz 3D con temas y guía de montaje»).
No se ha hecho **push**: el repositorio solo existe en local, y el usuario no lo ha pedido todavía.

## Dónde estamos

O_RTMk es un refractómetro de ángulo crítico casero. El plan son tres modelos de presupuesto creciente:

| Modelo | Idea | Estado |
|---|---|---|
| **M1 mínimo** (25–45 €) | Láser 650 nm + varilla de vidrio (abanico) + prisma N-BK7 + muestra en el pocillo de una placa de aluminio + regla en una pantalla. Termómetro de ±1 °C, sin control de temperatura. | **Terminado**: CAD, motor, interfaz, montaje y documentación |
| **M2 intermedio** | Detector en vez del ojo y temperatura estabilizada | **Siguiente**: pendiente de las respuestas del usuario (abajo) |
| **M3** | Por definir (gama alta) | — |

Resultados del M1:
- Incertidumbre de ±1,5 °Bx (k = 2). El término dominante es la lectura a ojo de la regla.
- Con sacarosa al 20 % el borde cae a 25,14 mm en la regla.
- El rango medible va de n = 1,2956 a 1,4912.
- Con una muestra recién sacada de la nevera, el error baja de 0,1 °Bx a los 104 s.

## Estructura

```
engine/        Motor en C++20 (CMake presets). CLI: ortmk optica|regla|incertidumbre|termico|materiales
  include/ortmk/Design.hpp       diseno.json (exportado del CAD) → estructuras
  include/ortmk/LaserOptics.hpp  trazado del abanico, perfil en la regla, incertidumbre (GUM)
  include/ortmk/Thermal.hpp      térmico transitorio 2D (volúmenes finitos, Euler implícito, Cholesky en banda)
  tests/test_main.cpp            26 pruebas (ctest: 3 ejecutables)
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

# Documentación
python3 modelos/M1_minimo/docs/figuras/generar_figuras_m1.py
python3 modelos/M1_minimo/docs/generar_montaje_tex.py
cd modelos/M1_minimo/docs && pdflatex m1_minimo.tex && pdflatex m1_minimo.tex
python3 modelos/M1_minimo/fabricacion/generar_plantillas.py

# Interfaz
cd interfaz && dotnet build ORTMk.sln -c Release && dotnet run --project ORTMk.App -c Release
```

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

## Siguiente paso: M2

Propuesta presentada al usuario (presupuesto de unos 80–150 €):
1. **Detector en lugar del ojo.** Una cámara USB o de Raspberry Pi, o un sensor de línea, lee el perfil. El motor localiza el borde por ajuste del perfil. Objetivo: alrededor de ±0,2–0,3 °Bx.
2. **Temperatura estabilizada.** Una Peltier o una resistencia en la placa, con una sonda NTC o PT100 calibrada y control PID. El modelo térmico ya admite fuentes de tipo `potencia`, `temperatura` y `flujo`.
3. **Opcional:** un LED de 589 nm con filtro, para medir directamente nD.

**Preguntas abiertas** (hay que hacérselas al usuario antes de empezar):
- presupuesto;
- cámara o sensor de línea;
- Peltier o solo resistencia;
- qué componentes tiene ya (Raspberry Pi, Arduino o ESP32, webcam).

Plan una vez respondidas: crear `modelos/M2_*` siguiendo el patrón del M1:
- `parametros`, `cad.py` (con colores y descripciones) y exportador;
- `montaje.json` y plantillas;
- documentación con figuras.

En el motor y la interfaz:
- añadir al motor el modelo del detector (píxeles, ruido, ajuste del borde) y el lazo PID térmico;
- añadir a la interfaz el selector de modelo.

Convenciones:
- Todo en español.
- Los commits terminan con `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- No hacer push sin que el usuario lo pida.
