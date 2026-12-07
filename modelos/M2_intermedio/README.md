# M2 — intermedio

La óptica del M1 (puntero láser de 650 nm, varilla que abre el abanico, prisma BK7 de 25 mm y
muestra en el pocillo de una placa de aluminio), con estos cambios:

- **Sensor de línea TCD1304** (3648 píxeles de 8 µm) en lugar de la pantalla con regla. Va a 46 mm
  del prisma, de modo que n = 1,323–1,484 (0–78 °Bx) ocupa toda la fila. Un motor de vibración de
  móvil mueve la varilla unas micras para que el moteado del láser cambie en cada lectura y se
  promedie: sin él, el moteado multiplica la incertidumbre por siete.
- **NTC de 10 kΩ calibrada a ±0,1 °C** en un taladro lateral de la placa.
- **Versión completa:** una Peltier de 20×20 mm (±6 W) con disipador y ventilador, controlada por
  un PID que lee la NTC (consigna de 20 °C). Lleva también dos mejillas de aluminio que abrazan las
  caras triangulares del prisma, que no son ópticas.

**Resultado** (`ortmk incertidumbre`, sacarosa al 20 %): **U(k = 2) = ±0,10 °Bx**. Lo que más pesa:

1. La dispersión supuesta de la muestra al pasar de 650 a 589 nm (±5 % de la del agua, con patrón de
   sacarosa).
2. El ruido del detector, ±0,6 px.
3. El gradiente entre la NTC y la cara de medida: 0,7 °C con 28 °C de ambiente.

Sin la Peltier, midiendo a la temperatura ambiente con ATC, queda en ±0,11 °Bx. Esa versión es un
modelo aparte: `../M2_sin_peltier` (mismo CAD con `"con_peltier": false`).

**Coste** (`costes.json`, comparativa en `../comparativa_costes.md`): 130–245 € (típico 188 €;
491.000–926.000 COP). Sin Peltier: 104–200 € (típico 152 €).

## Archivos

| Archivo | Qué es |
|---|---|
| `cad/parametros_m2.json` | cotas, sensor, Peltier y PID |
| `cad/m2_cad.py` | construye `M2_intermedio.FCStd` y `.step` (comprueba que no se solapan); con `"con_peltier": false`, el del M2 sin Peltier |
| `diseno.json` | lo que lee el motor (exportado con `../comun/exportar_diseno.py`) |
| `escenario_m2.json` | escenario térmico: 28 °C de ambiente, muestra de nevera a 8 °C, mejillas, disipador |
| `costes.json` | lista de materiales con precios mínimo y máximo y sensibilidad |

```bash
freecad modelos/M2_intermedio/cad/m2_cad.py                     # con colores (Xvfb vale); freecadcmd: sin colores
ORTMK_FCSTD=modelos/M2_intermedio/cad/M2_intermedio.FCStd freecadcmd modelos/comun/exportar_diseno.py
B=engine/cmake-build-release/ortmk; D=modelos/M2_intermedio/diseno.json
$B detector --diseno $D --muestra sacarosa:20 --T 20
$B incertidumbre --diseno $D --muestra sacarosa:20 --T 20 --gradiente 0.7
$B termico --diseno $D --escenario modelos/M2_intermedio/escenario_m2.json [--sin-mejillas] [--sin-control]
```

Documento: `docs/m2_intermedio.pdf` (figuras con `docs/figuras/generar_figuras_m2.py`, que también
escribe las tablas de materiales, electrónica y cables desde `costes.json` y `electronica.json`).

- `electronica.json`: qué hace cada placa, dónde va, sus pines y los 17 cables. Lo leen el CAD
  (que construye las placas con sus piezas y los cables con su recorrido) y la interfaz (pestaña
  Electrónica: diagrama de bloques y 3D con la placa o el cable resaltados).
- `montaje.json`: guía de montaje en 19 pasos (pestaña Montaje de la interfaz).
- `fabricacion/plantillas_m2.pdf` (`generar_plantillas_m2.py`): panel 1:1 con placas y cables,
  taladrado de la placa y de las mejillas, tabla de cableado.

Es un estudio de coste: no tiene firmware.
