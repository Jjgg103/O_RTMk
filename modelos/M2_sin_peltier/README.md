# M2 — sin Peltier

El M2 sin control de temperatura. Tiene la misma óptica (puntero láser de 650 nm, varilla con motor de
vibración y prisma BK7 de 25 mm), el mismo sensor de línea TCD1304, la NTC calibrada a ±0,1 °C, las
mejillas del prisma y el BME280. No lleva Peltier, disipador, ventilador, puente H, fuente de 12 V,
regulador ni deflector. La placa de aluminio está a la temperatura de la sala y la medida se pasa a
20 °C con la corrección ATC. Todo se alimenta por el USB del ordenador, que da unos 0,2 A.

**Resultado** (`ortmk incertidumbre`, sacarosa al 20 %, `--barometro`):

- A 28 °C de ambiente (peor caso): **U(k = 2) = ±0,11 °Bx**, con un gradiente NTC–cara de medida de
  0,5 °C que sale del modelo térmico.
- A 22 °C: U = ±0,09 °Bx.

Lo que más pesa es la ATC con el dn/dT del agua (±10 % a priori). Ese término crece con la distancia
a 20 °C, porque con Peltier se mide a 20 °C y no hace falta. Le siguen la dispersión supuesta de la
muestra (650 → 589 nm) y el ruido del detector.

**Térmico** (`ortmk termico`, 28 °C de ambiente y muestra de nevera a 8 °C): con sacarosa al 20 %,
el error baja de 0,1 °Bx a los **135 s**, frente a 70 s en el M2 completo. Con la del escenario, al
12 %, tarda 144 s. El modelo incluye el panel de DM como anclaje térmico. La electrónica disipa 0,97 W (0,19 A a 5 V). El aire
junto a la óptica se calienta 1,5 °C, un supuesto sin deflector.

**Coste** (`costes.json`): 104–200 € (típico 152 €; 393.000–756.000 COP; comprando desde Colombia,
471.000–1.048.000 COP). Son 36 € menos que el M2 completo, con +0,01 °Bx de incertidumbre a 28 °C.

## Archivos

| Archivo | Qué es |
|---|---|
| `cad/parametros_m2_sin_peltier.json` | cotas y sensor, con `"con_peltier": false` |
| `cad/m2sp_cad.py` | ejecuta el CAD del M2 (`../M2_intermedio/cad/m2_cad.py`) con estos parámetros y esta electrónica; construye `M2_sin_peltier.FCStd` y `.step` |
| `diseno.json` | lo que lee el motor (exportado con `../comun/exportar_diseno.py`) |
| `electronica.json` | ESP32, sensor, NTC, láser, motor, placa de conexiones y BME280; 11 cables |
| `escenario_m2_sin_peltier.json` | escenario térmico: 28 °C de ambiente, muestra de nevera, mejillas, electrónica a 5 V |
| `costes.json` | lista de materiales |
| `montaje.json` | guía de montaje en 16 pasos (pestaña Montaje de la interfaz) |
| `fabricacion/plantillas_m2_sin_peltier.pdf` | panel 1:1 (182 × 117 mm), taladrado de la placa y las mejillas, tabla de cableado |

```bash
DISPLAY=:77 freecad modelos/M2_sin_peltier/cad/m2sp_cad.py
ORTMK_FCSTD=modelos/M2_sin_peltier/cad/M2_sin_peltier.FCStd freecadcmd modelos/comun/exportar_diseno.py
B=engine/cmake-build-release/ortmk; D=modelos/M2_sin_peltier/diseno.json
$B termico --diseno $D --escenario modelos/M2_sin_peltier/escenario_m2_sin_peltier.json
$B incertidumbre --diseno $D --muestra sacarosa:20 --T 28 --gradiente 0.5 --barometro
python3 modelos/M2_intermedio/fabricacion/generar_plantillas_m2.py modelos/M2_sin_peltier
```

No tiene PDF propio: la parte común está en `../M2_intermedio/docs/m2_intermedio.pdf`.
