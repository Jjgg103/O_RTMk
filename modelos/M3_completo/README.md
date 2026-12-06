# M3 — completo (instrumento de referencia)

El diseño de referencia del proyecto: LED ámbar con difusor y filtro interferencial de 589,3 nm,
prisma de N-SF11 a medida, lente de f ≈ 64 mm y sensor de línea TCD1304 en su plano focal, con la
montura del prisma termostatada a 20,00 °C (Pt100 clase 1/3 DIN + MAX31865, Peltier de 30 mm con PID).
Como los otros modelos, es por ahora un **estudio de coste**.

| | |
|---|---|
| Coste | 339–954 € (típico 646 €; 1.281.000–3.606.000 COP) |
| Incertidumbre U(k=2) | ±0,02 °Bx (sacarosa al 20 %) |
| Rango | nD 1,30–1,54 (0–95 °Bx) |
| Montaje | 20–40 h, más 2–4 semanas de espera por las piezas a medida |

## Archivos

- `cad/m3_cad.py`: construye el CAD (`M3_completo.FCStd`, `.step`, 73 piezas sin interferencias). La
  óptica sale del motor (`ortmk geometria --salida cad/geometria_m3.json`); las demás cotas, de
  `cad/parametros_m3.json`. Las utilidades comunes (placas, cables, comprobación de choques) están en
  `modelos/comun/cad_comun.py`.
- `diseno.json`: exportado con `modelos/comun/exportar_diseno.py`; es de tipo «instrumento» (sin
  láser). La interfaz lo muestra en 3D, Montaje, Electrónica, Térmico y Costes.
- `electronica.json`: qué hace cada placa, dónde va, sus pines, el calor que disipa y los 15 cables.
- `montaje.json`: guía de montaje en 17 pasos.
- `escenario_m3.json`: escenario térmico (28 °C, muestra de nevera) con el calor de la electrónica,
  el disipador de 2 K/W y la Peltier con su modelo físico.
- `costes.json`: lista de materiales.
- `docs/m3_completo.pdf` (13 páginas): costes, óptica, electrónica, temperatura, incertidumbre,
  otras muestras y montaje. Las figuras y tablas las genera `docs/figuras/generar_figuras_m3.py`
  a partir del motor y de los JSON del modelo (tarda poco más de un minuto).

```bash
engine/cmake-build-release/ortmk geometria --salida modelos/M3_completo/cad/geometria_m3.json
DISPLAY=:77 freecad modelos/M3_completo/cad/m3_cad.py            # con colores (Xvfb vale)
ORTMK_FCSTD=modelos/M3_completo/cad/M3_completo.FCStd freecadcmd modelos/comun/exportar_diseno.py
B=engine/cmake-build-release/ortmk
$B incertidumbre --muestra sacarosa:20                             # instrumento de referencia
$B termico --diseno modelos/M3_completo/diseno.json --escenario modelos/M3_completo/escenario_m3.json
```

## Temperatura y consumo

Con 28 °C de ambiente, la Peltier saca 4,4 W de la montura con 0,6 W eléctricos (eficiencia 7,7) y
el disipador se queda a 30,5 °C. La cara de medida queda a 0,04 °C de la Pt100 y todo el instrumento
consume 1,8 W (0,15 A a 12 V). Con 35 °C sigue sin saturarse: la Peltier gasta 2,6 W, la eficiencia
baja a 3,4 y el gradiente sube a 0,13 °C. La electrónica disipa unos 0,5 W bajo la óptica, más
0,7 W del ventilador, que salen con el aire del disipador; un deflector, como el del M2, evita que
ese calor suba a la montura.

La óptica y la incertidumbre del motor usan su instrumento por defecto (del que sale este CAD), no
el `diseno.json`.
