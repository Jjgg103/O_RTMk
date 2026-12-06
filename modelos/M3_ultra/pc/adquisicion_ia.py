#!/usr/bin/env python3
"""O_RTMk — M3 ultra: adquisición automática dirigida por una IA (Claude) desde el PC.

Autor: Juan José García Gil. Desarrollado con la ayuda de Claude (Anthropic).

El PC hace dos cosas:
  1. Carga el diseño en la FPGA con UFBR (una vez por sesión, porque la SRAM se borra al apagar):
       UFBR_DATA=modelos/M3_ultra/fpga/placa ufbr build modelos/M3_ultra/fpga/ortmk_ultra.vhd \
           --board digilent-cmod-a7-35-dip --program
  2. Dirige la medida. Claude decide cuándo está estable la celda, cuántas lecturas promediar, si una
     medida es buena o hay que repetirla (burbujas que ven los piezoeléctricos, deriva de temperatura o
     presión, borde poco nítido) y redacta el informe. No toca directamente el hardware: solo tiene las
     herramientas de abajo, que comprueban sus propios límites. El borde lo busca el motor O_RTMk
     («ortmk analizar», método del modelo) con la calibración del instrumento.

Uso:
  python3 adquisicion_ia.py --muestra "zumo de naranja, lote 12"            # FPGA real (/dev/ttyUSB1)
  python3 adquisicion_ia.py --simulado sacarosa:20 --sin-ia               # sin hardware ni API
  python3 adquisicion_ia.py --simulado sacarosa:20 --evento-burbuja       # con IA: ¿la detecta?

Credenciales de la API (solo para el modo con IA): ant auth login   (o la variable ANTHROPIC_API_KEY).
Requiere: pip install anthropic pyserial numpy
"""

from __future__ import annotations

import argparse
import json
import math
import os
import random
import shutil
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass, field
from pathlib import Path

AQUI = Path(__file__).resolve().parent
RAIZ = AQUI.parents[2]                       # carpeta O_RTMk
ORTMK = RAIZ / "engine" / "cmake-build-release" / "ortmk"
INSTRUMENTO = AQUI.parent / "instrumento.json"
CELDA = AQUI.parent / "celda.json"
NPIX = 3694
MODELO_IA = "claude-opus-5-5"

# ---- mapa de registros de la FPGA (ortmk_ultra.vhd) ---------------------------------------------
R_ID, R_CTRL, R_LECTURAS, R_TINT, R_ESTADO = 0, 1, 2, 3, 4
R_COD_IN, R_COD_OUT, R_DUTY_L, R_DUTY_T, R_MS_D1, R_MS_D2, R_BME_PT = 5, 6, 7, 8, 9, 10, 11
R_I2C_REQ, R_I2C_DATO, R_PZ_CUENTA, R_PZ_ULTIMO = 12, 13, 14, 15
R_SP_IN, R_KP_L, R_KI_L, R_MAX_L, R_SP_OUT, R_KP_T, R_KI_T, R_MAX_T = 16, 17, 18, 19, 20, 21, 22, 23
R_MS = 24
B_LED, B_BOMBA, B_VAL_IN, B_VAL_OUT, B_LASER, B_TEC, B_ADQ = 0, 1, 2, 3, 4, 5, 6


# ---- termistores: código del ADS1220 ↔ °C (divisor ratiométrico con Steinhart–Hart) -------------
@dataclass
class Termistor:
    """NTC en la rama baja de un divisor con R_ref arriba, referencia = tensión del divisor (ratiométrico).
    A, B, C: Steinhart–Hart de la calibración (los de un NTC 10 kΩ B3950 genérico por defecto)."""
    r_ref: float = 10000.0
    A: float = 1.125308852e-3
    B: float = 2.347236e-4
    C: float = 8.5663516e-8

    def a_celsius(self, codigo: int) -> float:
        x = max(1, min(2**23 - 2, codigo)) / 2**23          # fracción de la referencia
        r = self.r_ref * x / (1 - x)
        ln = math.log(r)
        return 1.0 / (self.A + self.B * ln + self.C * ln**3) - 273.15

    def a_codigo(self, celsius: float) -> int:
        lo, hi = 1, 2**23 - 2                                # el código baja al calentarse (NTC)
        for _ in range(60):
            mid = (lo + hi) // 2
            if self.a_celsius(mid) > celsius:
                lo = mid
            else:
                hi = mid
        return lo


# ---- presión del MS5837-02BA (hoja de datos, primer orden) ---------------------------------------
def ms5837_hPa(d1: int, d2: int, c: list[int]) -> tuple[float, float]:
    dT = d2 - c[5] * 256
    temp = 2000 + dT * c[6] / 2**23
    off = c[2] * 2**17 + (c[4] * dT) / 2**6
    sens = c[1] * 2**16 + (c[3] * dT) / 2**7
    p = (d1 * sens / 2**21 - off) / 2**15                   # centésimas de mbar
    return p / 100.0, temp / 100.0


# ---- FPGA real por la UART ----------------------------------------------------------------------
class FPGA:
    def __init__(self, puerto: str):
        import serial  # pyserial
        self.s = serial.Serial(puerto, 1_000_000, timeout=1.0)
        self.term_in, self.term_out = Termistor(), Termistor()
        self.ctrl = 0
        ident = self.leer(R_ID)
        if ident != 0x4F525533:
            raise RuntimeError(f"la FPGA no responde como ortmk_ultra (id = {ident:#x}): ¿está cargado el diseño con UFBR?")
        self.prom = [0] + [self._i2c(0x76, 0xA0 + 2 * k, 2) for k in range(1, 7)]  # coeficientes del MS5837

    def _trama(self, cmd: int, reg: int, valor: int = 0) -> bytes:
        self.s.write(bytes([0xA5, cmd, reg]) + (valor & 0xFFFFFFFF).to_bytes(4, "big"))
        r = self.s.read(6)
        if len(r) != 6 or r[0] != 0x5A:
            raise RuntimeError("la FPGA no contesta por la UART")
        return r

    def escribir(self, reg: int, valor: int):
        self._trama(0x57, reg, valor)

    def leer(self, reg: int) -> int:
        return int.from_bytes(self._trama(0x52, reg)[2:], "big")

    def _con_signo(self, v: int, bits: int = 32) -> int:
        return v - (1 << bits) if v & (1 << (bits - 1)) else v

    def _i2c(self, addr: int, reg: int, n: int) -> int:
        self.escribir(R_I2C_REQ, (addr << 16) | (reg << 8) | n)
        time.sleep(0.02)
        return self.leer(R_I2C_DATO) & ((1 << (8 * n)) - 1)

    def bit(self, b: int, on: bool):
        self.ctrl = (self.ctrl | (1 << b)) if on else (self.ctrl & ~(1 << b))
        self.escribir(R_CTRL, self.ctrl)

    def configurar_control(self, consigna_C: float, desfase_K: float):
        # PID en códigos: el NTC baja el código al calentarse, así que el láser (que calienta) tiene
        # ganancias negativas en código; la Peltier, con su salida positiva = calentar, también.
        self.escribir(R_SP_IN, self.term_in.a_codigo(consigna_C) & 0xFFFFFF)
        self.escribir(R_KP_L, (-60) & 0xFFFF)
        self.escribir(R_KI_L, (-2) & 0xFFFF)
        self.escribir(R_MAX_L, 4095)
        self.escribir(R_SP_OUT, self.term_out.a_codigo(consigna_C - desfase_K) & 0xFFFFFF)
        self.escribir(R_KP_T, (-200) & 0xFFFF)
        self.escribir(R_KI_T, (-4) & 0xFFFF)
        self.escribir(R_MAX_T, 900)
        self.bit(B_LASER, True)
        self.bit(B_TEC, True)

    def estado(self) -> dict:
        d1, d2 = self.leer(R_MS_D1), self.leer(R_MS_D2)
        p, tp = ms5837_hPa(d1, d2, self.prom) if self.prom[1] else (float("nan"), float("nan"))
        return {
            "t_s": self.leer(R_MS) / 1000.0,
            "T_interior_C": self.term_in.a_celsius(self._con_signo(self.leer(R_COD_IN))),
            "T_exterior_C": self.term_out.a_celsius(self._con_signo(self.leer(R_COD_OUT))),
            "laser_fraccion": self._con_signo(self.leer(R_DUTY_L)) / 4095,
            "peltier_fraccion": self._con_signo(self.leer(R_DUTY_T)) / 1023,
            "presion_muestra_hPa": p,
            "piezo_eventos": self.leer(R_PZ_CUENTA),
            "piezo_ultimo_s": self.leer(R_PZ_ULTIMO) / 1000.0,
        }

    def adquirir(self, lecturas: int) -> list[int]:
        self.escribir(R_LECTURAS, lecturas)
        self.bit(B_LED, True)
        self.escribir(R_CTRL, self.ctrl | (1 << B_ADQ))
        time.sleep(0.016 * lecturas + 0.05)
        while self.leer(R_ESTADO) & 1:
            time.sleep(0.01)
        self.bit(B_LED, False)
        self.s.write(bytes([0xA5, 0x46, 0, 0, 0, 0, 0]))
        cab = self.s.read(1)
        datos = self.s.read(3 * NPIX)
        if cab != b"\x5b" or len(datos) != 3 * NPIX:
            raise RuntimeError("volcado de la suma incompleto")
        return [int.from_bytes(datos[3 * i:3 * i + 3], "big") for i in range(NPIX)]

    def fluidica(self, bomba: bool, entrada: bool, salida: bool):
        self.bit(B_BOMBA, bomba)
        self.bit(B_VAL_IN, entrada)
        self.bit(B_VAL_OUT, salida)


# ---- FPGA simulada con el motor ------------------------------------------------------------------
class FPGASimulada:
    """Sustituye al hardware: temperaturas y presión de «ortmk celda» y perfiles de «ortmk simular»."""

    def __init__(self, muestra: str, burbuja: bool = False, semilla: int = 1):
        self.muestra = muestra
        self.rng = random.Random(semilla)
        self.t0 = time.monotonic()
        self.reloj = 0.0                            # segundos simulados (avanzan con esperar/adquirir)
        self.burbuja_t = 60.0 if burbuja else None
        self.burbuja_activa = False
        sal = subprocess.run([str(ORTMK), "celda", "--celda", str(CELDA), "--muestra", muestra, "--sin-instantaneas", "--json"],
                             capture_output=True, text=True, check=True)
        r = json.loads(sal.stdout)
        self.t = r["t_s"]
        self.s = r["series"]
        self.piezo = [d["t_s"] for d in r["piezo_detecciones"]]

    def _i(self) -> int:
        return min(len(self.t) - 1, max(0, int(self.reloj / (self.t[1] - self.t[0]))))

    def avanzar(self, segundos: float):
        self.reloj += segundos

    def estado(self) -> dict:
        i = self._i()
        eventos = [t for t in self.piezo if t <= self.reloj]
        if self.burbuja_t is not None and self.reloj >= self.burbuja_t:
            eventos.append(self.burbuja_t)
            self.burbuja_activa = True
        return {
            "t_s": round(self.reloj, 1),
            "T_interior_C": round(self.s["T_lectura_interior"][i], 5),
            "T_exterior_C": round(self.s["T_lectura_exterior"][i], 4),
            "laser_fraccion": round(self.s["laser_W"][i] / 0.4, 3),
            "peltier_fraccion": round(self.s["peltier_W"][i] / 3.0, 3),
            "presion_muestra_hPa": round(self.s["P_lectura_hPa"][i], 2),
            "piezo_eventos": len(eventos),
            "piezo_ultimo_s": max(eventos) if eventos else None,
        }

    def contacto(self) -> float:
        return self.s["T_contacto"][self._i()]

    def adquirir(self, lecturas: int, carpeta: Path) -> tuple[Path, Path, Path]:
        """Suma de «lecturas» perfiles simulados (como la BRAM de la FPGA) y la devuelve como CSV."""
        T = self.contacto()
        suma = None
        for _ in range(lecturas):
            base = carpeta / f"sim{self.rng.randrange(10**9)}"
            subprocess.run([str(ORTMK), "simular", "--config", str(INSTRUMENTO), "--muestra", self.muestra, "--T", f"{T:.5f}",
                            "--semilla", str(self.rng.randrange(10**6)), "--salida", str(base) + ".csv"],
                           capture_output=True, check=True)
            cols = []
            for k in ("muestra", "referencia", "oscuridad"):
                with open(f"{base}_{k}.csv") as f:
                    next(f)
                    cols.append([float(x.split(",")[1]) for x in f])
            if self.burbuja_activa:
                # Una burbuja sobre la cara de medida: esa zona ve aire y refleja del todo también por debajo
                # del borde. 30 % de la luz reflejada de la zona de la burbuja: reflexión total también por debajo del borde.
                cols[0] = [m + 0.3 * max(0.0, r - m) for m, r in zip(cols[0], cols[1])]
            suma = cols if suma is None else [[a + b for a, b in zip(s, c)] for s, c in zip(suma, cols)]
        self.avanzar(0.016 * lecturas + 0.2)
        rutas = []
        for k, col in zip(("m", "r", "d"), suma):
            p = carpeta / f"suma_{k}.csv"
            p.write_text("pixel,adu\n" + "".join(f"{i},{v / lecturas:.3f}\n" for i, v in enumerate(col)))
            rutas.append(p)
        return tuple(rutas)

    def fluidica(self, *a):
        pass


# ---- análisis con el motor -----------------------------------------------------------------------
def analizar(m: Path, r: Path, d: Path, T: float, calibrado: Path | None) -> dict:
    cmd = [str(ORTMK), "analizar", "--config", str(INSTRUMENTO), "--perfil", str(m), "--referencia", str(r), "--oscuridad", str(d),
           "--T", f"{T:.5f}", "--metodo", "modelo", "--json"]
    if calibrado:
        cmd += ["--calibrado", str(calibrado)]
    out = subprocess.run(cmd, capture_output=True, text=True)
    if out.returncode != 0:
        return {"ok": False, "mensaje": out.stderr.strip()}
    return json.loads(out.stdout)


@dataclass
class Sesion:
    hw: object
    carpeta: Path
    muestra: str
    calibrado: Path | None = None
    medidas: list = field(default_factory=list)
    log: list = field(default_factory=list)
    esperado_s: float = 0.0

    def estado(self) -> dict:
        e = self.hw.estado()
        self.log.append(e)
        return e

    def esperar(self, segundos: float) -> dict:
        segundos = max(1.0, min(300.0, segundos))
        if isinstance(self.hw, FPGASimulada):
            self.hw.avanzar(segundos)
        else:
            time.sleep(segundos)
        self.esperado_s += segundos
        return self.estado()

    def medir(self, lecturas: int) -> dict:
        lecturas = int(max(1, min(255, lecturas)))
        antes = self.estado()
        if isinstance(self.hw, FPGASimulada):
            m, r, d = self.hw.adquirir(lecturas, self.carpeta)
        else:
            # Referencia (prisma seco) y oscuridad: se miden en la calibración y se guardan en la carpeta.
            suma = self.hw.adquirir(lecturas)
            m = self.carpeta / "suma_m.csv"
            m.write_text("pixel,adu\n" + "".join(f"{i},{v / lecturas:.3f}\n" for i, v in enumerate(suma)))
            r, d = self.carpeta / "referencia.csv", self.carpeta / "oscuridad.csv"
        despues = self.estado()
        T = 0.5 * (antes["T_interior_C"] + despues["T_interior_C"])
        a = analizar(m, r, d, T, self.calibrado)
        res = {
            "ok": a.get("ok", False), "lecturas": lecturas, "T_C": round(T, 5),
            "deriva_T_mK": round(1000 * (despues["T_interior_C"] - antes["T_interior_C"]), 2),
            "presion_hPa": despues["presion_muestra_hPa"],
            "piezo_eventos_durante": despues["piezo_eventos"] - antes["piezo_eventos"],
            "n_20": a.get("n_20"), "brix": a.get("brix"), "borde_px": a.get("borde_px"),
            "anchura_borde_px": a.get("anchura_borde_px"), "contraste": a.get("contraste"), "mensaje": a.get("mensaje", ""),
        }
        if res["ok"] and res["presion_hPa"] is not None:
            # Corrección a 1 atm por la compresibilidad (agua: 1,55·10⁻⁵ por bar).
            res["n_20_1atm"] = res["n_20"] - 1.55e-5 * (res["presion_hPa"] - 1013.25) / 1000.0
        self.medidas.append(res)
        return res


# ---- protocolo sin IA (reglas fijas) -------------------------------------------------------------
def protocolo_fijo(s: Sesion) -> str:
    e = s.estado()
    for _ in range(20):                                  # hasta 10 min esperando la estabilidad
        e2 = s.esperar(30)
        if abs(e2["T_interior_C"] - 20.0) < 0.002 and abs(e2["T_interior_C"] - e["T_interior_C"]) < 0.001:
            break
        e = e2
    ms = [s.medir(16) for _ in range(3)]
    ok = [m for m in ms if m["ok"] and m["contraste"] > 0.38]   # contraste bajo: burbuja en la cara de medida
    if len(ok) < 2:
        s.hw.fluidica(True, True, True)
        if isinstance(s.hw, FPGASimulada):
            s.hw.burbuja_activa, s.hw.burbuja_t = False, None
        else:
            time.sleep(10)
        s.hw.fluidica(False, False, False)
        s.esperar(60)
        ms = [s.medir(16) for _ in range(3)]
        ok = [m for m in ms if m["ok"] and m["contraste"] > 0.38]
    if len(ok) < 2:
        return "No se pudo medir: " + "; ".join(m["mensaje"] or f"contraste {m['contraste']:.2f}" for m in ms)
    b = [m["brix"] for m in ok]
    media = sum(b) / len(b)
    dispersion = max(b) - min(b)
    aviso = " AVISO: dispersión mayor de 0,01 °Bx o transitorios en los piezoeléctricos: repetir." if dispersion > 0.01 or any(m["piezo_eventos_durante"] for m in ok) else ""
    return f"{s.muestra}: {media:.3f} °Bx (n20 = {ok[0]['n_20']:.6f}), {len(ok)} medidas de 16 lecturas, dispersión {dispersion:.4f} °Bx.{aviso}"


# ---- protocolo con IA ----------------------------------------------------------------------------
SISTEMA = """Eres el operador automático del refractómetro O_RTMk M3 ultra (ángulo crítico, 589,3 nm, sensor TCD1304).
La muestra está encerrada en una celda de cilindros concéntricos termostatada a 20,000 °C: una Peltier enfría el
cilindro exterior y un láser calienta el interior; un sensor piezorresistivo mide la presión de la muestra y dos
piezoeléctricos avisan de transitorios (golpes, burbujas que colapsan, válvulas).

Tu trabajo: obtener una medida fiable del índice nD20 (y del °Brix si es una disolución de azúcar) con la menor
cantidad de tiempo, y redactar el informe.
- Antes de medir, la temperatura interior debe estar a 20,000 ± 0,002 °C y sin deriva (< 1 mK entre lecturas).
- Una medida es buena si su borde tiene contraste y anchura normales (con este instrumento, contraste ≈ 0,42 y
  anchura ≈ 31 px en una muestra transparente) y no hubo transitorios piezoeléctricos durante ella. Un contraste
  que cae (< 0,38) con el borde en su sitio es la firma de una burbuja sobre la cara de medida: parte de la luz se
  refleja del todo y la lectura se desplaza hacia índices bajos. Repite las que no lo sean; si hay transitorios repetidos o el borde se ensancha,
  sospecha de una burbuja en la cara de medida y vacía y vuelve a llenar la celda (purgar_y_rellenar).
- Haz al menos 3 medidas buenas. El resultado es la media; la dispersión entre ellas debe ser < 0,005 °Bx
  (≈ 7·10⁻⁶ en índice); si no lo es, pide más lecturas por medida (hasta 64) o más medidas (como mucho 8).
- La presión de la muestra no es 1 atm (celda cerrada): usa n_20_1atm, que ya está corregido.
Termina con un informe breve en español: muestra, resultado con su incertidumbre (U(k=2) ≈ 0,008 °Bx del
instrumento más la dispersión de tus medidas), condiciones (T, presión), medidas descartadas y por qué, e
incidencias. No inventes datos: usa solo lo que devuelven las herramientas."""


def protocolo_ia(s: Sesion) -> tuple[str, dict]:
    import anthropic
    from anthropic import beta_tool

    @beta_tool
    def estado_instrumento() -> str:
        """Lee el estado de la celda: temperaturas interior y exterior (°C), potencia del láser y de la Peltier
        (fracción), presión de la muestra (hPa) y número e instante del último transitorio piezoeléctrico."""
        return json.dumps(s.estado(), ensure_ascii=False)

    @beta_tool
    def esperar(segundos: float) -> str:
        """Espera a que la celda se estabilice y devuelve el estado al terminar.

        Args:
            segundos: tiempo de espera, de 1 a 300 s.
        """
        return json.dumps(s.esperar(segundos), ensure_ascii=False)

    @beta_tool
    def medir(lecturas: int) -> str:
        """Hace una medida: la FPGA suma «lecturas» perfiles del sensor y el motor busca el borde (método del modelo).
        Devuelve n_20, n_20_1atm (corregido a 1 atm), °Brix, píxel y anchura del borde, contraste, temperatura,
        deriva durante la medida (mK), presión y transitorios piezoeléctricos durante la medida.

        Args:
            lecturas: perfiles promediados, de 1 a 255 (16 es lo normal; 64 si el ruido no basta).
        """
        return json.dumps(s.medir(lecturas), ensure_ascii=False)

    @beta_tool
    def purgar_y_rellenar() -> str:
        """Vacía la celda y la vuelve a llenar con la muestra (bomba y válvulas). Úsalo si sospechas de una
        burbuja. La temperatura tarda luego unos 30–60 s en volver a la consigna."""
        s.hw.fluidica(True, True, True)
        if isinstance(s.hw, FPGASimulada):
            s.hw.burbuja_activa = False
            s.hw.burbuja_t = None
        else:
            time.sleep(10)
        s.hw.fluidica(False, False, False)
        return json.dumps({"hecho": True, "estado": s.esperar(5)}, ensure_ascii=False)

    client = anthropic.Anthropic()
    runner = client.beta.messages.tool_runner(
        model=MODELO_IA,
        max_tokens=16000,
        thinking={"type": "adaptive"},
        output_config={"effort": "medium"},
        betas=["server-side-fallback-2026-07-01"],
        fallbacks="default",                       # si el modelo declina, el servidor reintenta con otro
        cache_control={"type": "ephemeral"},     # el bucle reenvía siempre el mismo prefijo: se cobra a 1/20
        system=SISTEMA,
        tools=[estado_instrumento, esperar, medir, purgar_y_rellenar],
        messages=[{"role": "user", "content": f"Mide la muestra: {s.muestra}."}],
        max_iterations=40,
    )
    uso = {"entrada": 0, "salida": 0, "cache_lectura": 0, "cache_escritura": 0}
    final = None
    for msg in runner:
        final = msg
        u = msg.usage
        uso["entrada"] += u.input_tokens
        uso["salida"] += u.output_tokens
        uso["cache_lectura"] += getattr(u, "cache_read_input_tokens", 0) or 0
        uso["cache_escritura"] += getattr(u, "cache_creation_input_tokens", 0) or 0
        for b in msg.content:
            if b.type == "tool_use":
                print(f"  IA → {b.name}({json.dumps(b.input, ensure_ascii=False)})", flush=True)
    if final is None or final.stop_reason == "refusal":
        return "La IA no terminó la medida (rechazo o sin respuesta).", uso
    texto = "".join(b.text for b in final.content if b.type == "text")
    # Coste aproximado con los precios de Claude Opus 5.5 (USD por millón de tokens): 4 entrada, 20 salida,
    # 0,20 lectura de caché, 5 escritura de caché (1,25 × entrada).
    uso["coste_USD"] = round((uso["entrada"] * 4 + uso["salida"] * 20 + uso["cache_lectura"] * 0.2 + uso["cache_escritura"] * 5) / 1e6, 4)
    return texto, uso


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--muestra", default="muestra sin nombre", help="descripción de la muestra (para el informe)")
    ap.add_argument("--puerto", default="/dev/ttyUSB1", help="UART de la Cmod A7 (el FTDI crea dos: JTAG y UART)")
    ap.add_argument("--simulado", metavar="S", help="sin hardware: muestra del motor (p. ej. sacarosa:20)")
    ap.add_argument("--evento-burbuja", action="store_true", help="simulado: una burbuja aparece a los 60 s")
    ap.add_argument("--sin-ia", action="store_true", help="protocolo fijo, sin llamar a la API")
    ap.add_argument("--calibrado", type=Path, help="instrumento calibrado (ortmk calibrar --salida …)")
    ap.add_argument("--salida", type=Path, help="guardar medidas, registro e informe (JSON)")
    a = ap.parse_args()
    if not ORTMK.exists():
        sys.exit(f"falta el motor: compílelo (cd engine && cmake --build --preset release); se busca {ORTMK}")
    carpeta = Path(tempfile.mkdtemp(prefix="ortmk_ultra_"))
    try:
        if a.simulado:
            hw = FPGASimulada(a.simulado, a.evento_burbuja)
            nombre = a.muestra if a.muestra != "muestra sin nombre" else a.simulado
        else:
            hw = FPGA(a.puerto)
            hw.configurar_control(20.0, 1.5)
            nombre = a.muestra
        s = Sesion(hw, carpeta, nombre, a.calibrado)
        t0 = time.monotonic()
        if a.sin_ia:
            informe, uso = protocolo_fijo(s), {}
        else:
            informe, uso = protocolo_ia(s)
        print("\n" + informe)
        if uso:
            print(f"\nUso de la API: {uso}")
        print(f"Tiempo de instrumento: {s.esperado_s:.0f} s de espera, {len(s.medidas)} medidas; reloj real {time.monotonic() - t0:.0f} s")
        if a.salida:
            a.salida.write_text(json.dumps({"informe": informe, "medidas": s.medidas, "registro": s.log, "uso_api": uso},
                                           ensure_ascii=False, indent=1))
    finally:
        shutil.rmtree(carpeta, ignore_errors=True)


if __name__ == "__main__":
    main()
