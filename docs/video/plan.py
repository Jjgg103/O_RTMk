"""Plan del video de un modelo: piezas agrupadas por componente, explosión, giros, cámara y etiquetas.

Lo importan el script de Blender (escena.py) y el compositor de etiquetas (componer.py), así que los dos ven
exactamente la misma línea de tiempo. Sin dependencias: solo math y json.

Unidades: mm y segundos. El sistema gira sobre Z alrededor del centro del modelo (el origen de la escena).
"""
import json
import math
import os
import random

FPS = 30
W_PIEZA = math.radians(3.0)        # giro de cada pieza: 3 °/s (una vuelta en 2 min)
W_SISTEMA = 1.5 * W_PIEZA          # giro de todo el sistema sobre Z: 1,5 veces el de las piezas
T_INTRO = 1.5                      # montado y quieto
T_EXPLOSION = 1.2                  # separación brusca: sale rápido y frena al llegar; no gira nada todavía
T_ARRANQUE = 2.0                   # tras la explosión, los giros aceleran suavemente hasta su ritmo lento
T_PAUSA = 3.0                      # ya separado y girando, vista general antes del recorrido
T_TRANS = 1.6                      # viaje de la cámara de una pieza a la siguiente
T_FIJO = 4.6                       # zoom quieto sobre la pieza, con su etiqueta
T_FINAL = 3.0                      # vuelta a la vista general
T_CIERRE = 2.5
DERIVA = 0.06                      # tras la explosión las piezas siguen alejándose muy despacio (6 % más al final)
ELEVACION = math.radians(24.0)
AZIMUT = math.radians(-58.0)
LENTE_MM = 50.0
SENSOR_MM = 36.0
ANCHO, ALTO = 1920, 1080
DESPLAZ_ZOOM = 0.17                # desplazamiento de la imagen en el zoom: la pieza a la izquierda, la etiqueta a la derecha
ALFA_RESTO = 0.10                  # opacidad de las demás piezas durante el zoom
ALFA_GRANDE = 0.30                 # panel, bastidor, caja, cables: velados para que no tapen el resto

TITULOS = {
    "ADS1220": "ADC ADS1220", "Aislante": "Aislante de aerogel", "BME280": "Sensor ambiental BME280",
    "Bastidor": "Bastidor", "Cables": "Cables", "Caja": "Caja", "Celda": "Celda de cilindros concéntricos",
    "DRV8874": "Puente H DRV8874", "Deflector": "Deflector de aire", "Disipador": "Disipador",
    "DriverLED": "Driver del LED", "ESP32": "Microcontrolador ESP32", "Entrada12V": "Entrada de 12 V",
    "FFC": "Cable plano del sensor", "FPGA": "FPGA Cmod A7-35T", "Fluidica": "Bomba y válvulas",
    "LED": "Fuente de luz (LED ámbar)", "Laser": "Puntero láser", "Lente": "Lente y su tubo",
    "MAX31865": "Convertidor MAX31865", "MB102": "Fuente MB102", "MS5837": "Sensor de presión MS5837",
    "Mejillas": "Mejillas del prisma", "Montura": "Montura", "MotorVibracion": "Motor de vibración",
    "Muestra": "Muestra", "NTC": "Termistor NTC", "Panel": "Panel", "Pantalla": "Pantalla con regla",
    "Peltier": "Módulo Peltier", "Piezo": "Discos piezoeléctricos", "Placa": "Placa base",
    "PlacaConexiones": "Placa de conexiones", "PlacaSensor": "Placa del sensor", "Prisma": "Prisma",
    "Protoboard": "Protoboard", "Pt100": "Sonda Pt100", "PuenteH": "Puente H y filtro LC",
    "Puentes": "Puentes rígidos", "Regulador5V": "Regulador de 5 V", "STM32": "Microcontrolador STM32",
    "Sensor": "Sensor de línea TCD1304", "SensorLinea": "Sensor de línea TCD1304",
    "SoporteLaser": "Soporte del láser", "SoporteSensor": "Soporte del sensor", "Soportes": "Soportes",
    "TacoPrisma": "Taco del prisma", "TacoVarilla": "Taco de la varilla", "Tapa": "Tapa del pocillo",
    "Termistores": "Termistores NTC", "Termometro": "Termómetro de sonda", "TuboFuente": "Tubo de la fuente de luz",
    "TuboLente": "Tubo de la lente", "ULN2003": "Driver ULN2003", "Varilla": "Varilla de vidrio",
    "Ventanas": "Ventanas de zafiro", "Ventilador": "Ventilador",
}

MATERIALES = {
    "FR4": "FR4 (fibra de vidrio y epoxi)", "N-BK7": "vidrio óptico N-BK7", "N-SF11": "vidrio óptico N-SF11 (índice alto)",
    "PEEK": "PEEK (plástico técnico)", "acero_inox": "acero inoxidable", "aerogel": "aerogel de sílice",
    "aluminio": "aluminio", "aluminio_anodizado": "aluminio anodizado", "cartulina": "cartulina",
    "cobre_dorado": "cobre dorado", "madera_MDF": "tablero de DM", "muestra": "la muestra líquida que se mide",
    "nitrogeno": "nitrógeno", "peltier_modulo": "cerámica y semiconductor de teluro de bismuto", "zafiro": "zafiro",
}
# Grupos cuyos sólidos no traen material en el diseño (componentes comprados) y de los que se sabe cuál es.
MATERIAL_GRUPO = {
    "Cables": "cobre con aislante plástico", "Puentes": "cobre con aislante plástico",
    "Sensor": "silicio (CCD) en encapsulado cerámico", "SensorLinea": "silicio (CCD) en encapsulado cerámico",
    "Ventilador": "plástico, con motor eléctrico",
}
MATERIAL_COMPRADO = "componente comprado (varios materiales)"


def _diametro(texto):
    """«Ø16 mm» → «de 16 mm de diámetro»: en pantalla, Ø se confunde con el símbolo de vacío."""
    import re
    return re.sub(r"(\b(?:de|a) )?Ø(\d+(?:[.,]\d+)?)(?: ?mm)?",
                  lambda m: f"{'a ' if m.group(1) == 'a ' else 'de '}{m.group(2)} mm de diámetro", texto)


def _suave(u):
    """Arranque y llegada suaves (smootherstep), u en [0, 1]."""
    u = min(1.0, max(0.0, u))
    return u * u * u * (u * (6 * u - 15) + 10)


def _rot(eje, ang, v):
    """Rodrigues: gira v un ángulo ang alrededor del eje unitario eje."""
    c, s = math.cos(ang), math.sin(ang)
    kx, ky, kz = eje
    x, y, z = v
    d = kx * x + ky * y + kz * z
    cx, cy, cz = ky * z - kz * y, kz * x - kx * z, kx * y - ky * x
    return (x * c + cx * s + kx * d * (1 - c), y * c + cy * s + ky * d * (1 - c), z * c + cz * s + kz * d * (1 - c))


def _rotz(ang, v):
    c, s = math.cos(ang), math.sin(ang)
    return (c * v[0] - s * v[1], s * v[0] + c * v[1], v[2])


def _sum(*vs):
    return tuple(sum(c) for c in zip(*vs))


def _mul(k, v):
    return tuple(k * c for c in v)


def _norm(v):
    return math.sqrt(sum(c * c for c in v))


class Plan:
    def __init__(self, carpeta_modelo):
        self.carpeta = carpeta_modelo
        d = json.load(open(os.path.join(carpeta_modelo, "diseno.json"), encoding="utf-8"))
        self.nombre = d.get("modelo", os.path.basename(carpeta_modelo))
        try:
            self.nombre = json.load(open(os.path.join(carpeta_modelo, "costes.json"), encoding="utf-8"))["nombre"]
        except (OSError, KeyError, ValueError):
            pass
        self.solidos = d["solidos3d"]
        self._agrupar()
        self._explosion()
        self._orden()
        self._tiempos()

    # ---------------------------------------------------------------- piezas
    def _agrupar(self):
        grupos = {}
        for i, s in enumerate(self.solidos):
            grupos.setdefault(s["grupo"], []).append(i)
        lo = [min(s["caja"][k] for s in self.solidos) for k in range(3)]
        hi = [max(s["caja"][k + 3] for s in self.solidos) for k in range(3)]
        self.centro = tuple((a + b) / 2 for a, b in zip(lo, hi))
        self.radio = 0.5 * _norm([b - a for a, b in zip(lo, hi)])
        self.grupos = []
        for clave, idx in grupos.items():
            glo = [min(self.solidos[i]["caja"][k] for i in idx) for k in range(3)]
            ghi = [max(self.solidos[i]["caja"][k + 3] for i in idx) for k in range(3)]
            self.grupos.append(dict(
                clave=clave, solidos=idx, lo=glo, hi=ghi,
                centro=tuple((a + b) / 2 for a, b in zip(glo, ghi)),
                medidas=[b - a for a, b in zip(glo, ghi)],
                titulo=TITULOS.get(clave, clave),
                material=self._material(clave, idx),
                texto=_diametro(self._texto(clave, idx)),
            ))

    def _material(self, clave, idx):
        por_volumen = sorted(idx, key=lambda i: -(self.solidos[i].get("volumen_mm3") or 0))
        for i in por_volumen:
            m = self.solidos[i].get("material") or ""
            if m:
                return MATERIALES.get(m, m.replace("_", " "))
        return MATERIAL_GRUPO.get(clave, MATERIAL_COMPRADO)

    def _texto(self, clave, idx):
        n = len(idx)
        if clave == "Cables":
            return f"{n} cables: llevan la alimentación y las señales entre las placas, los sensores y los actuadores; cada uno sigue la ruta del CAD."
        if clave == "Puentes":
            return f"{n} puentes de cable rígido cortados a medida: unen los módulos pinchados en la protoboard."
        relleno = ("tiras de pines", "bornas")

        def util(i):
            t = self.solidos[i].get("descripcion", "")
            det = t.split(": ", 1)[-1]
            return not det.startswith(relleno)
        cands = [i for i in idx if util(i)] or idx
        mejor = max(cands, key=lambda i: self.solidos[i].get("volumen_mm3") or 0)
        t = self.solidos[mejor].get("descripcion", "").strip()
        t = t[0].upper() + t[1:] if t else ""
        return t if t.endswith(".") else t + "."

    def _explosion(self):
        """Desplazamiento final de cada grupo y de cada sólido dentro de su grupo, y eje de giro."""
        rnd = random.Random(7)
        diag = 2 * self.radio
        for k, g in enumerate(self.grupos):
            d = [a - b for a, b in zip(g["centro"], self.centro)]
            gdiag = _norm(g["medidas"])
            grande = gdiag > 0.6 * diag
            if grande:
                # Panel, bastidor, caja: se apartan por su eje más delgado y giran en su plano (no barren el resto)
                eje = min(range(3), key=lambda j: g["medidas"][j])
                sentido = 1.0 if d[eje] > 0 else -1.0
                o = [0.0, 0.0, 0.0]
                o[eje] = sentido * max(0.55 * self.radio, 0.9 * g["medidas"][eje] + 0.25 * self.radio)
                ejg = [0.0, 0.0, 0.0]
                ejg[eje] = 1.0
            else:
                dist = _norm(d)
                if dist < 0.12 * self.radio:
                    o = [0.0, 0.0, (1 if d[2] >= 0 else -1) * 0.45 * self.radio]
                else:
                    o = [0.85 * c + 0.18 * self.radio * c / dist for c in d]
                # eje casi vertical con una inclinación al azar de hasta 25°
                inc, az = math.radians(rnd.uniform(5, 25)), rnd.uniform(0, 2 * math.pi)
                ejg = [math.sin(inc) * math.cos(az), math.sin(inc) * math.sin(az), math.cos(inc)]
            g["grande"] = grande
            g["desplazamiento"] = tuple(o)
            g["eje"] = tuple(ejg)
            g["sentido_giro"] = 1.0 if k % 2 == 0 else -1.0
            # las piezas de un mismo componente también se separan un poco entre sí
            abre = 0.7 if (grande or all(a <= b <= c for a, b, c in zip(g["lo"], self.centro, g["hi"]))) else 0.3
            g["abre"] = {}
            for i in g["solidos"]:
                c = self.solidos[i]["caja"]
                cs = [(c[j] + c[j + 3]) / 2 for j in range(3)]
                g["abre"][i] = tuple(abre * (a - b) for a, b in zip(cs, g["centro"]))
            # radio del grupo ya abierto (para el zoom) y vértice de anclaje de la flecha (el más cercano al centro)
            r = 0.0
            mejor, dmin = None, 1e18
            for i in g["solidos"]:
                for v in self.solidos[i]["vertices"]:
                    p = _sum(v, g["abre"][i])
                    dd = _norm([a - b for a, b in zip(p, g["centro"])])
                    r = max(r, dd)
                    dv = _norm([a - b for a, b in zip(v, g["centro"])])
                    if dv < dmin:
                        dmin, mejor = dv, (i, tuple(v))
            g["radio"] = max(r, 4.0)
            g["ancla"] = mejor  # (sólido, vértice en coordenadas del modelo)

        self._separar()
        # cámara: si hay una pieza grande (panel, bastidor) apartada de lado, se empieza mirando desde el lado opuesto
        lado = [g for g in self.grupos if g["grande"] and math.hypot(*g["desplazamiento"][:2]) > 1e-6]
        self.azimut = AZIMUT
        if lado:
            gx, gy = max(lado, key=lambda g: _norm(g["medidas"]))["desplazamiento"][:2]
            self.azimut = math.atan2(-gy, -gx) + math.radians(25)

    def _separar(self):
        """Relajado: aparta las esferas de los componentes (menos los grandes) hasta que no se solapan.
        La explosión radial no separa piezas que van una dentro de otra (prisma, montura, muestra, tapa)."""
        mov = [g for g in self.grupos if not g["grande"]]
        pos = {id(g): [a - b + c for a, b, c in zip(g["centro"], self.centro, g["desplazamiento"])] for g in mov}
        rnd = random.Random(3)
        for _ in range(400):
            quieto = True
            for a in range(len(mov)):
                for b in range(a + 1, len(mov)):
                    ga, gb = mov[a], mov[b]
                    pa, pb = pos[id(ga)], pos[id(gb)]
                    d = [x - y for x, y in zip(pb, pa)]
                    dist = _norm(d)
                    minimo = 0.8 * (ga["radio"] + gb["radio"]) + 0.02 * self.radio
                    if dist >= minimo:
                        continue
                    quieto = False
                    if dist < 1e-6:
                        d = [rnd.uniform(-1, 1) for _ in range(3)]
                        dist = _norm(d)
                    u = [x / dist for x in d]
                    falta = (minimo - dist) * 0.5
                    # el pequeño se mueve más que el grande
                    wa = gb["radio"] / (ga["radio"] + gb["radio"])
                    for j in range(3):
                        pa[j] -= u[j] * falta * wa
                        pb[j] += u[j] * falta * (1 - wa)
            if quieto:
                break
        for g in mov:
            g["desplazamiento"] = tuple(p - (a - b) for p, a, b in zip(pos[id(g)], g["centro"], self.centro))
        # centro y radio de la nube ya separada (para el encuadre general; los grandes van velados y no cuentan)
        ps = [([a - b + c for a, b, c in zip(g["centro"], self.centro, g["desplazamiento"])], g["radio"]) for g in mov]
        lo = [min(p[j] - r for p, r in ps) for j in range(3)]
        hi = [max(p[j] + r for p, r in ps) for j in range(3)]
        self.centro_abierto = tuple((a + b) / 2 for a, b in zip(lo, hi))
        self.radio_abierto = max(max(_norm([p[j] - self.centro_abierto[j] for j in range(3)]) + r for p, r in ps),
                                 self.radio)

    def _orden(self):
        """Recorrido: primero el prisma (el corazón del instrumento) y después por ángulo alrededor de Z."""
        def az(g):
            p = _sum(_sum(g["centro"], _mul(-1, self.centro)), g["desplazamiento"])
            return math.atan2(p[1], p[0])
        resto = sorted([g for g in self.grupos if g["clave"] != "Prisma"], key=az)
        prim = [g for g in self.grupos if g["clave"] == "Prisma"]
        self.recorrido = prim + resto

    def _tiempos(self):
        self.t_recorrido = T_INTRO + T_EXPLOSION + T_PAUSA
        self.t_fin_recorrido = self.t_recorrido + len(self.recorrido) * (T_TRANS + T_FIJO)
        self.duracion = self.t_fin_recorrido + T_FINAL + T_CIERRE
        self.fotogramas = int(round(self.duracion * FPS))

    # ---------------------------------------------------------------- movimiento
    def explosion(self, t):
        u = min(1.0, max(0.0, (t - T_INTRO) / T_EXPLOSION))
        e = 1 - (1 - u) ** 4      # brusca: casi toda la distancia en el primer tercio, y frena al llegar
        if t > T_INTRO + T_EXPLOSION:
            e += DERIVA * (t - T_INTRO - T_EXPLOSION) / max(1.0, self.duracion - T_INTRO - T_EXPLOSION)
        return e

    def _tiempo_giro(self, t):
        """Tiempo «efectivo» de giro: cero hasta acabar la explosión; después acelera durante T_ARRANQUE
        (rampa lineal de velocidad) y sigue a ritmo constante."""
        s = t - T_INTRO - T_EXPLOSION
        if s <= 0:
            return 0.0
        if s < T_ARRANQUE:
            return s * s / (2 * T_ARRANQUE)
        return s - T_ARRANQUE / 2

    def angulo_sistema(self, t):
        return W_SISTEMA * self._tiempo_giro(t)

    def angulo_pieza(self, g, t):
        return g["sentido_giro"] * W_PIEZA * self._tiempo_giro(t)

    def centro_grupo(self, g, t):
        """Centro de giro del grupo en coordenadas de la escena (el sistema ya girado)."""
        p = _sum(_sum(g["centro"], _mul(-1, self.centro)), _mul(self.explosion(t), g["desplazamiento"]))
        return _rotz(self.angulo_sistema(t), p)

    def punto(self, g, i, v, t):
        """Posición en la escena del vértice v (coordenadas del modelo) del sólido i del grupo g."""
        e = self.explosion(t)
        local = _sum(_sum(v, _mul(-1, g["centro"])), _mul(e, g["abre"][i]))
        local = _rot(g["eje"], self.angulo_pieza(g, t), local)
        p = _sum(_sum(g["centro"], _mul(-1, self.centro)), _mul(e, g["desplazamiento"]), local)
        return _rotz(self.angulo_sistema(t), p)

    # ---------------------------------------------------------------- cámara y etiquetas
    def _fov_v(self):
        return 2 * math.atan((SENSOR_MM * ALTO / ANCHO) / 2 / LENTE_MM)

    def _encuadre_general(self, t):
        # la cámara retrocede más despacio que la explosión: las piezas salen hacia los bordes y luego se acomoda
        e = _suave((t - T_INTRO) / (T_EXPLOSION + 2.3))
        r = self.radio + (self.radio_abierto - self.radio) * e
        obj = _rotz(self.angulo_sistema(t), _mul(e, self.centro_abierto))
        return obj, r / math.sin(self._fov_v() / 2) * 0.95, 0.0

    def _encuadre_grupo(self, g, t):
        d = g["radio"] / math.sin(self._fov_v() / 2) * 1.55
        return self.centro_grupo(g, t), max(d, 0.08 * self.radio + 30.0), DESPLAZ_ZOOM

    def tramo(self, t):
        """(índice en el recorrido, fase, u) con fase 'antes', 'viaje', 'fijo', 'final'."""
        if t < self.t_recorrido:
            return None, "antes", 0.0
        if t >= self.t_fin_recorrido:
            return len(self.recorrido) - 1, "final", min(1.0, (t - self.t_fin_recorrido) / T_FINAL)
        k = int((t - self.t_recorrido) // (T_TRANS + T_FIJO))
        r = (t - self.t_recorrido) - k * (T_TRANS + T_FIJO)
        if r < T_TRANS:
            return k, "viaje", r / T_TRANS
        return k, "fijo", (r - T_TRANS) / T_FIJO

    def camara(self, t):
        """(objetivo, distancia, desplazamiento x de la imagen)."""
        k, fase, u = self.tramo(t)
        if fase == "antes":
            return self._encuadre_general(t)
        if fase == "final":
            a = self._encuadre_grupo(self.recorrido[k], t)
            b = self._encuadre_general(t)
            s = _suave(u)
        elif fase == "viaje":
            a = self._encuadre_general(t) if k == 0 else self._encuadre_grupo(self.recorrido[k - 1], t)
            b = self._encuadre_grupo(self.recorrido[k], t)
            s = _suave(u)
        else:
            return self._encuadre_grupo(self.recorrido[k], t)
        obj = tuple(x + (y - x) * s for x, y in zip(a[0], b[0]))
        # la distancia se interpola en escala logarítmica: el zoom se ve uniforme
        dist = math.exp(math.log(a[1]) + (math.log(b[1]) - math.log(a[1])) * s)
        return obj, dist, a[2] + (b[2] - a[2]) * s

    def posicion_camara(self, t):
        obj, dist, despl = self.camara(t)
        dirc = (math.cos(ELEVACION) * math.cos(self.azimut), math.cos(ELEVACION) * math.sin(self.azimut), math.sin(ELEVACION))
        return _sum(obj, _mul(dist, dirc)), obj, despl

    def alfa(self, g, t):
        """Opacidad relativa del grupo: las demás piezas se atenúan mientras se mira una."""
        k, fase, u = self.tramo(t)
        normal = ALFA_GRANDE if g["grande"] else 1.0      # en la vista general
        resto = ALFA_RESTO * normal                        # mientras se mira otra pieza
        if fase == "antes":
            # las piezas grandes se velan mientras se separan
            return 1.0 + (normal - 1.0) * _suave((t - T_INTRO) / T_EXPLOSION)
        actual = self.recorrido[k]
        if fase == "final":
            a = 1.0 if g is actual else resto
            return a + (normal - a) * _suave(u)
        if fase == "viaje":
            antes = normal if k == 0 else (1.0 if g is self.recorrido[k - 1] else resto)
            despues = 1.0 if g is actual else resto
            return antes + (despues - antes) * _suave(u)
        return 1.0 if g is actual else resto

    def etiqueta(self, t):
        """(grupo, avance de la flecha 0–1, opacidad del texto 0–1) o None."""
        k, fase, u = self.tramo(t)
        if fase != "fijo":
            return None
        s = u * T_FIJO
        flecha = _suave(s / 0.7)
        texto = _suave((s - 0.45) / 0.45)
        salida = _suave((T_FIJO - s) / 0.45)
        return self.recorrido[k], flecha * salida, texto * salida
