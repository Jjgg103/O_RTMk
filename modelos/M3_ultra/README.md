# M3 ultra — compacto con FPGA

Un M3 encogido y automatizado. Como los demás modelos, es un **estudio de coste**: está diseñado y
simulado, no fabricado.

| | M3 completo | M3 ultra |
|---|---|---|
| Coste de las piezas | 342–964 € (típico 653 €) | 802–2.218 € (típico 1.510 €) + 0,05–0,25 € de IA por medida |
| U (k = 2), sacarosa al 20 % | ±0,02 °Bx | ±0,008 °Bx |
| Temperatura | montura con Peltier y ventilador, Pt100 | celda cerrada: Peltier sin ventilador + láser de 808 nm, 0,02 mK de estabilidad |
| Presión | BME280 (aire) | MS5837 (muestra encerrada) + piezoeléctricos + BME280 |
| Control | STM32 | FPGA Cmod A7-35T en protoboard, cargada con UFBR |
| Medida | el usuario pulsa «medir» | una IA (Claude) decide, repite, purga y redacta el informe |
| Tamaño | bastidor de sobremesa | caja de 107 × 124 × 137 mm |

## Qué hay en la carpeta

| Archivo | Qué es |
|---|---|
| `instrumento.json` | Óptica: prisma N-SF11 de 14 mm, filtro de 3 nm, lente f ≈ 39 mm a 10,5 mm del prisma, TCD1304 con ADC de 16 bits. Generado con `ortmk diseno --relleno 0.55 --ancho 14` y retocado. |
| `celda.json` | Celda de cilindros concéntricos para `ortmk celda`: regiones (r, z), láser, Peltier, termistores, presión, piezoeléctricos, serpentín y un escenario (28 °C de ambiente, muestra a 8 °C, golpe a los 400 s y microburbuja a los 650 s). |
| `cad/ultra_cad.py` | CAD en FreeCAD. La óptica sale de `cad/geometria_ultra.json` (motor) y la celda se construye por revolución de las regiones de `celda.json`, así que el CAD y el motor son el mismo instrumento. 110 piezas sin interferencias. |
| `diseno.json` | Exportado del CAD para la interfaz (`modelos/comun/exportar_diseno.py`). Sin piezas del modelo térmico 2D: la térmica de este modelo es la de la pestaña Celda. |
| `fpga/ortmk_ultra.vhd` | Diseño de la FPGA en un solo archivo: lectura del TCD1304 y del AD7980 con suma de lecturas en BRAM, ADS1220, I²C (MS5837 y BME280), dos PID (láser y Peltier), contador de piezoeléctricos, bomba y válvulas, UART a 1 Mbaud. |
| `fpga/tb_ortmk_ultra.vhd` | Banco de pruebas en GHDL (registro de identificación, escritura y lectura, adquisición de dos lecturas con un AD7980 simulado). |
| `fpga/placa/` | Tarjeta para UFBR con los 48 pines DIP de la Cmod A7 (el catálogo de LiteX solo trae 2 LED y 1 botón), importada del XDC oficial de Digilent. |
| `pc/adquisicion_ia.py` | Programa del PC: habla con la FPGA, analiza el borde con el motor y deja que Claude dirija la medida. Tiene modo simulado (sin hardware) y modo sin IA. |
| `electronica.json`, `montaje.json`, `costes.json` | Lo que leen las pestañas Electrónica, Montaje y Costes de la interfaz. |
| `docs/m3_ultra.pdf` | Documento del modelo: materiales en € y COP, óptica, celda, electrónica y FPGA, incertidumbre, adquisición simulada y montaje. Lo regenera `docs/figuras/generar_figuras_ultra.py` (~3 min) y luego `pdflatex` dos veces en `docs/`. |

## Cómo se reproduce

```sh
# Óptica e incertidumbre
engine/cmake-build-release/ortmk geometria --config modelos/M3_ultra/instrumento.json --salida modelos/M3_ultra/cad/geometria_ultra.json
engine/cmake-build-release/ortmk incertidumbre --config modelos/M3_ultra/instrumento.json --muestra sacarosa:20 --lecturas 16 \
    --termometro 0.01 --gradiente 0.007 --desfase-prisma 0.03 --tolerancia-nm 0.5 \
    --barometro --celda-cerrada --sobrepresion 18 --sensor-presion 5 --u-patrones 5e-6

# Celda (≈ 45 s)
engine/cmake-build-release/ortmk celda --celda modelos/M3_ultra/celda.json

# CAD y exportación
freecadcmd modelos/M3_ultra/cad/ultra_cad.py
ORTMK_FCSTD=modelos/M3_ultra/cad/M3_ultra.FCStd freecadcmd modelos/comun/exportar_diseno.py

# FPGA: simulación y bitstream (openXC7, ≈ 40 s)
cd modelos/M3_ultra/fpga && ghdl -a --std=08 ortmk_ultra.vhd tb_ortmk_ultra.vhd && ghdl -r --std=08 tb_ortmk_ultra --stop-time=200ms
export UFBR_DATA=modelos/M3_ultra/fpga/placa
ufbr map   modelos/M3_ultra/fpga/ortmk_ultra.vhd --board digilent-cmod-a7-35-dip
ufbr build modelos/M3_ultra/fpga/ortmk_ultra.vhd --board digilent-cmod-a7-35-dip [--program]

# Adquisición
python3 modelos/M3_ultra/pc/adquisicion_ia.py --simulado sacarosa:20 --sin-ia --evento-burbuja   # sin hardware ni API
ant auth login   # o la variable ANTHROPIC_API_KEY
python3 modelos/M3_ultra/pc/adquisicion_ia.py --muestra "zumo, lote 12" --calibrado calibrado.json --salida medida.json
```

## Resultados (simulados)

- **Celda**, con 28 °C de ambiente y la muestra a 8 °C:
  - el serpentín la deja a 18,4 °C al entrar;
  - a los 27 s el error ya es menor de 0,005 °Bx;
  - en régimen, la muestra sobre el prisma queda a −0,0066 °C del termistor, con 0,02 mK de estabilidad;
  - el láser gasta 25 mW de media, la Peltier 0,06 W y el conjunto 1,74 W;
  - el disipador, sin ventilador, se queda a 29,5 °C;
  - la presión de la muestra encerrada sube 17 hPa al calentarse;
  - los piezoeléctricos detectan el golpe y la microburbuja.
- **Incertidumbre**: u(n) = 6,5·10⁻⁶, es decir, U = ±0,008 °Bx. Manda el índice asignado a los patrones (5·10⁻⁶).
- **FPGA**: el banco de pruebas pasa. El bitstream ocupa el 4,4 % de las LUT, 3 BRAM y 4 DSP, y cumple tiempos: llega a 40,7 MHz y la placa va a 12 MHz.
- **Adquisición simulada**, protocolo fijo:
  - sin burbuja: 19,999 °Bx, con una dispersión de 0,0018 °Bx;
  - con una burbuja: el contraste del borde baja de 0,42 a 0,30 y la lectura se va −1,7 °Bx. El protocolo la detecta, purga y rellena la celda, y vuelve a 20,001 °Bx.

## Decisiones (elegidas por defecto, se pueden cambiar)

- **FPGA: Cmod A7-35T.** UFBR carga cualquier FPGA; esta va en DIP-48 y se pincha en la protoboard. Con otra placa basta con mapear los puertos.
- **Temperatura.** Un láser solo calienta. La Peltier deja el cilindro exterior 1,5 K por debajo de la consigna y el láser sube la muestra justo hasta 20,000 °C.
- **Presión.** Los piezoeléctricos no miden la presión estática: su carga se descarga en segundos. Por eso hay también un sensor piezorresistivo (MS5837) para la muestra encerrada.
- **IA: Claude Opus 5.5 por API, desde el PC.** Usa herramientas que comprueban sus propios límites: no toca directamente el hardware.
- **Prisma.** En el CAD es el trapecio real, rectificado a Ø14 mm en las aristas. El modelo axisimétrico de la celda lo trata como un cilindro de r = 7 mm.

## Limitaciones

- Los precios son de catálogo, no presupuestos. La celda (cobre dorado, aluminio y PEEK torneados) y el prisma son las partidas más inciertas.
- El coste de la IA por medida es una estimación: el programa no se ha probado contra la API real, solo con un cliente simulado.
- El modelo térmico es axisimétrico. Los láseres, que entran por dos puntos, se reparten como un anillo, y el prisma es un cilindro equivalente.
- Los coeficientes de los PID en la FPGA y la conversión de los termistores (Steinhart–Hart) son de partida: hay que ajustarlos con el hardware.
- La adquisición solo se ha probado en simulado; el documento `docs/m3_ultra.pdf` lo dice en cada cifra que sale de ahí.
