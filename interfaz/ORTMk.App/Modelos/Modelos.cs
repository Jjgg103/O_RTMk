using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using Avalonia;

namespace ORTMk.Modelos;

internal static class J
{
    public static double Num(JsonNode? n, double def = double.NaN)
    {
        if (n is JsonValue v)
        {
            if (v.TryGetValue(out double d)) return d;
            if (v.TryGetValue(out long l)) return l;
        }
        return def;
    }

    public static string Str(JsonNode? n, string def = "") => n is JsonValue v && v.TryGetValue(out string? s) ? s ?? def : def;

    public static double[] Arr(JsonNode? n) => n is JsonArray a ? a.Select(x => Num(x)).ToArray() : Array.Empty<double>();

    public static Point Pt(JsonNode? n) => n is JsonArray a && a.Count >= 2 ? new Point(Num(a[0]), Num(a[1])) : default;
}

// ---- diseño exportado del CAD -----------------------------------------------------------------
public readonly record struct V3(double X, double Y, double Z)
{
    public static V3 operator +(V3 a, V3 b) => new(a.X + b.X, a.Y + b.Y, a.Z + b.Z);
    public static V3 operator -(V3 a, V3 b) => new(a.X - b.X, a.Y - b.Y, a.Z - b.Z);
    public static V3 operator *(V3 a, double k) => new(a.X * k, a.Y * k, a.Z * k);
    public double Dot(V3 b) => X * b.X + Y * b.Y + Z * b.Z;
    public V3 Cross(V3 b) => new(Y * b.Z - Z * b.Y, Z * b.X - X * b.Z, X * b.Y - Y * b.X);
    public double Norma => Math.Sqrt(Dot(this));
    public V3 Unit() => this * (1.0 / Math.Max(1e-300, Norma));
}

/// <summary>Sólido del CAD para la vista 3D: malla de triángulos, aristas, silueta y color.</summary>
public sealed class Solido3D
{
    public string Nombre { get; init; } = "";
    public string Rol { get; init; } = "";
    /// <summary>Componente al que pertenece (una placa se compone de varias piezas); por defecto, el nombre.</summary>
    public string Grupo { get; init; } = "";
    public string Material { get; init; } = "";
    public string Descripcion { get; init; } = "";
    public Avalonia.Media.Color Color { get; init; }
    public double Alfa { get; init; } = 1;
    public double Volumen { get; init; }  // mm³
    public V3[] Vertices { get; init; } = Array.Empty<V3>();
    public int[] Triangulos { get; init; } = Array.Empty<int>();
    public List<V3[]> Aristas { get; } = new();
    public V3 Min, Max;
}

public sealed class Pieza
{
    public string Nombre { get; init; } = "";
    public string Rol { get; init; } = "";
    public string Material { get; init; } = "";
    public double Profundidad { get; init; }
    public List<Point[]> Poligonos { get; } = new();

    public double Area => Poligonos.Sum(p =>
    {
        double s = 0;
        for (int i = 0, j = p.Length - 1; i < p.Length; j = i++) s += p[j].X * p[i].Y - p[i].X * p[j].Y;
        return Math.Abs(s) / 2;
    });
}

public sealed class Diseno
{
    public string Archivo { get; init; } = "";
    public string Modelo { get; init; } = "";
    public string FuenteCad { get; init; } = "";
    /// <summary>«laser» (M1, M2: el motor calcula con --diseno) o «instrumento» (M3: solo para verlo).</summary>
    public string Tipo { get; init; } = "laser";
    public bool EsLaser => Tipo != "instrumento";
    /// <summary>El diseño trae la óptica del instrumento (M3): el motor puede simular su sensor.</summary>
    public bool HayInstrumento;
    public double AnchoBandaNm, BetaPrisma, FocalLente, RangoNMin, RangoNMax;
    public string VidrioPrisma = "";
    public List<Pieza> Piezas { get; } = new();
    public Point LaserOrigen, LaserDir;
    public double LongitudOnda, Potencia, DiametroHaz, Polarizacion;
    public bool HayVarilla;
    public Point VarillaCentro;
    public double VarillaRadio;
    public Point PantallaOrigen, PantallaDir;
    public double PantallaLongitud, PantallaResolucion;
    public string DetectorModelo = "";
    public int DetectorPixeles;
    public double DetectorPaso;
    public bool HayControl;
    public double ControlConsigna, ControlPmax;
    public bool HayTermometro;
    public Point PuntaTermometro;
    public double TermExactitud, TermResolucion, TermTau;
    public List<(string clave, string valor)> Parametros { get; } = new();
    public List<Solido3D> Solidos { get; } = new();

    public static Diseno Leer(string archivo)
    {
        var j = JsonNode.Parse(System.IO.File.ReadAllText(archivo)) ?? throw new InvalidOperationException("diseño vacío");
        var d = new Diseno { Archivo = archivo, Modelo = J.Str(j["modelo"]), FuenteCad = J.Str(j["fuente_cad"]), Tipo = J.Str(j["tipo"], "laser") };
        foreach (var pj in j["piezas"]?.AsArray() ?? new JsonArray())
        {
            var p = new Pieza
            {
                Nombre = J.Str(pj?["nombre"]), Rol = J.Str(pj?["rol"]), Material = J.Str(pj?["material"]),
                Profundidad = J.Num(pj?["profundidad_mm"]),
            };
            foreach (var poly in pj?["poligonos"]?.AsArray() ?? new JsonArray())
                p.Poligonos.Add(poly!.AsArray().Select(J.Pt).ToArray());
            d.Piezas.Add(p);
        }
        if (j["laser"] is JsonObject l)
        {
            d.LaserOrigen = J.Pt(l["origen"]);
            d.LaserDir = J.Pt(l["direccion"]);
            d.LongitudOnda = J.Num(l["longitud_onda_nm"]);
            d.Potencia = J.Num(l["potencia_mW"]);
            d.DiametroHaz = J.Num(l["diametro_haz_mm"]);
            d.Polarizacion = J.Num(l["polarizacion_deg"]);
        }
        if (j["varilla"] is JsonObject r)
        {
            d.HayVarilla = true;
            d.VarillaCentro = J.Pt(r["centro"]);
            d.VarillaRadio = J.Num(r["radio_mm"]);
        }
        if (j["pantalla"] is JsonObject s)
        {
            d.PantallaOrigen = J.Pt(s["origen"]);
            d.PantallaDir = J.Pt(s["direccion"]);
            d.PantallaLongitud = J.Num(s["longitud_mm"]);
            d.PantallaResolucion = J.Num(s["resolucion_mm"], 1);
        }
        if (j["detector"] is JsonObject de)
        {
            d.DetectorModelo = J.Str(de["modelo"]);
            d.DetectorPixeles = (int)J.Num(de["pixeles"]);
            d.DetectorPaso = J.Num(de["paso_um"]);
        }
        // Instrumento de luz reflejada (M3): la óptica del motor con la que se hizo el CAD.
        if (j["instrumento"] is JsonObject ins)
        {
            d.HayInstrumento = true;
            var sen = ins["sensor"];
            d.DetectorModelo = J.Str(sen?["modelo"]);
            d.DetectorPixeles = (int)J.Num(sen?["pixeles"], 0);
            d.DetectorPaso = J.Num(sen?["paso_um"], 0);
            d.LongitudOnda = J.Num(ins["fuente"]?["centro_nm"], 589.3);
            d.AnchoBandaNm = J.Num(ins["fuente"]?["fwhm_nm"], 10);
            d.VidrioPrisma = J.Str(ins["prisma"]?["vidrio"]);
            d.BetaPrisma = J.Num(ins["prisma"]?["beta_deg"]);
            d.FocalLente = J.Num(ins["lente"]?["focal_mm"]);
            d.RangoNMin = J.Num(ins["rango"]?["n_min"]);
            d.RangoNMax = J.Num(ins["rango"]?["n_max"]);
        }
        if (j["control"] is JsonObject co)
        {
            d.HayControl = true;
            d.ControlConsigna = J.Num(co["consigna_C"], 20);
            d.ControlPmax = J.Num(co["p_max_W"]);
        }
        if (j["termometro"] is JsonObject t)
        {
            d.HayTermometro = true;
            d.PuntaTermometro = J.Pt(t["punta"]);
            d.TermExactitud = J.Num(t["exactitud_C"]);
            d.TermResolucion = J.Num(t["resolucion_C"]);
            d.TermTau = J.Num(t["tau_s"]);
        }
        foreach (var sj in j["solidos3d"]?.AsArray() ?? new JsonArray())
        {
            V3 P3(JsonNode? n) => n is JsonArray a && a.Count >= 3 ? new V3(J.Num(a[0]), J.Num(a[1]), J.Num(a[2])) : default;
            var hex = J.Str(sj?["color"], "#cccccc");
            var so = new Solido3D
            {
                Nombre = J.Str(sj?["nombre"]), Rol = J.Str(sj?["rol"]), Material = J.Str(sj?["material"]),
                Grupo = J.Str(sj?["grupo"], J.Str(sj?["nombre"])),
                Descripcion = J.Str(sj?["descripcion"]),
                Color = Avalonia.Media.Color.TryParse(hex, out var col) ? col : Avalonia.Media.Colors.LightGray,
                Alfa = J.Num(sj?["alfa"], 1),
                Volumen = J.Num(sj?["volumen_mm3"], 0),
                Vertices = sj?["vertices"]?.AsArray().Select(P3).ToArray() ?? Array.Empty<V3>(),
                Triangulos = sj?["triangulos"]?.AsArray().SelectMany(t => t!.AsArray().Select(x => (int)J.Num(x))).ToArray() ?? Array.Empty<int>(),
            };
            foreach (var e in sj?["aristas"]?.AsArray() ?? new JsonArray()) so.Aristas.Add(e!.AsArray().Select(P3).ToArray());
            var c = J.Arr(sj?["caja"]);
            if (c.Length == 6) (so.Min, so.Max) = (new V3(c[0], c[1], c[2]), new V3(c[3], c[4], c[5]));
            d.Solidos.Add(so);
        }
        if (j["parametros"] is JsonObject ps)
            foreach (var (k, v) in ps)
                d.Parametros.Add((k, v is JsonValue jv && jv.TryGetValue(out double x) ? x.ToString("0.###") : J.Str(v)));
        return d;
    }

    /// <summary>Rectángulo que contiene las piezas (sin láser ni pantalla).</summary>
    public Rect LimitesPiezas()
    {
        var pts = Piezas.SelectMany(p => p.Poligonos.SelectMany(x => x)).ToList();
        if (pts.Count == 0) return new Rect(-30, -30, 60, 60);
        double x0 = pts.Min(p => p.X), x1 = pts.Max(p => p.X), y0 = pts.Min(p => p.Y), y1 = pts.Max(p => p.Y);
        return new Rect(x0, y0, x1 - x0, y1 - y0);
    }

    public Rect LimitesTodo()
    {
        var r = LimitesPiezas();
        foreach (var so in Solidos.Where(s => s.Rol != "panel"))
            r = r.Union(new Rect(so.Min.X, so.Min.Z, so.Max.X - so.Min.X, so.Max.Z - so.Min.Z));
        var pantallaFin = PantallaOrigen + PantallaDir * PantallaLongitud;
        foreach (var p in new[] { LaserOrigen - LaserDir * 35, LaserOrigen, PantallaOrigen, pantallaFin })
            r = r.Union(new Rect(p, new Size(0.001, 0.001)));
        return r;
    }
}

// ---- óptica -----------------------------------------------------------------------------------
public sealed record Rayo(Point[] Puntos, string Estado, double Potencia);

public sealed class ResultadoOptico
{
    public double NPrisma, NMuestra, ThetaC, Borde, AnchoBorde, Desenfoque, DnDs, ThetaMin, ThetaMax, NMin, NMax, FraccionMuestra;
    public double ZonaX0, ZonaX1, LongitudOnda;
    public List<Rayo> Rayos { get; } = new();
    // Solo en el instrumento de luz reflejada (M3): borde en píxeles, colocación de LED, lente y sensor, y cociente.
    public bool Instrumento;
    public double BordePx = double.NaN, DnPorPx = double.NaN, AperturaLente, FocalLente, PasoUm;
    public int Pixeles;
    public Point LedPos, LedEje, LenteCentro, LenteEje, SensorOrigen, SensorDir;
    public double SensorLongitud;
    public double[] Cociente = Array.Empty<double>();
    public double[] S = Array.Empty<double>(), I = Array.Empty<double>();

    public static ResultadoOptico Desde(JsonNode j)
    {
        var r = new ResultadoOptico
        {
            NPrisma = J.Num(j["n_prisma"]), NMuestra = J.Num(j["n_muestra"]), ThetaC = J.Num(j["theta_c_deg"]),
            Borde = J.Num(j["borde_mm"]), AnchoBorde = J.Num(j["anchura_borde_mm"]), Desenfoque = J.Num(j["desenfoque_borde_mm"]),
            DnDs = J.Num(j["dn_por_mm"]), ThetaMin = J.Num(j["theta_min_deg"]), ThetaMax = J.Num(j["theta_max_deg"]),
            NMin = J.Num(j["n_min"]), NMax = J.Num(j["n_max"]), FraccionMuestra = J.Num(j["fraccion_potencia_en_muestra"]),
            LongitudOnda = J.Num(j["longitud_onda_nm"]),
        };
        var z = J.Arr(j["zona_iluminada_mm"]);
        if (z.Length == 2) (r.ZonaX0, r.ZonaX1) = (z[0], z[1]);
        foreach (var rj in j["rayos"]?.AsArray() ?? new JsonArray())
            r.Rayos.Add(new Rayo(rj!["puntos"]!.AsArray().Select(J.Pt).ToArray(), J.Str(rj["estado"]), J.Num(rj["potencia"], 0)));
        r.S = J.Arr(j["pantalla"]?["s_mm"]);
        r.I = J.Arr(j["pantalla"]?["intensidad"]);
        if (J.Str(j["tipo"]) == "instrumento")
        {
            r.Instrumento = true;
            r.BordePx = J.Num(j["borde_px"]);
            r.DnPorPx = J.Num(j["dn_por_px"]);
            r.Cociente = J.Arr(j["pantalla"]?["cociente"]);
            r.LedPos = J.Pt(j["led"]?["posicion"]);
            r.LedEje = J.Pt(j["led"]?["eje"]);
            r.LenteCentro = J.Pt(j["lente"]?["centro"]);
            r.LenteEje = J.Pt(j["lente"]?["eje"]);
            r.AperturaLente = J.Num(j["lente"]?["apertura_mm"], 0);
            r.FocalLente = J.Num(j["lente"]?["focal_mm"], 0);
            r.SensorOrigen = J.Pt(j["sensor_linea"]?["origen"]);
            r.SensorDir = J.Pt(j["sensor_linea"]?["direccion"]);
            r.SensorLongitud = J.Num(j["sensor_linea"]?["longitud_mm"], 0);
            r.Pixeles = (int)J.Num(j["sensor_linea"]?["pixeles"], 0);
            r.PasoUm = J.Num(j["sensor_linea"]?["paso_um"], 0);
        }
        return r;
    }
}

// ---- térmico ----------------------------------------------------------------------------------
public sealed class PiezaTermica
{
    public int Indice;
    public string Nombre = "", Rol = "", Material = "";
    public double K, Rho, C, Emisividad, Difusividad, Area, Profundidad, Volumen, Masa, CapacidadCalorifica, T0;
    public double[] TMedia = Array.Empty<double>(), Almacenada = Array.Empty<double>(), Conveccion = Array.Empty<double>(),
        Radiacion = Array.Empty<double>(), Evaporacion = Array.Empty<double>(), Fuentes = Array.Empty<double>();
}

public sealed record Flujo(string De, string A, double[] W);

public sealed class ResultadoTermico
{
    public int Nx, Nz;
    public double X0, Z0, Dx;
    public int[] Celda = Array.Empty<int>();
    public List<PiezaTermica> Piezas { get; } = new();
    public List<Flujo> Flujos { get; } = new();
    public double[] T = Array.Empty<double>(), TContacto = Array.Empty<double>(), TSonda = Array.Empty<double>(),
        TLectura = Array.Empty<double>(), Balance = Array.Empty<double>(), NDReal = Array.Empty<double>(),
        ND20Est = Array.Empty<double>(), BrixEst = Array.Empty<double>();
    public double BrixReal, ND20Real, TBrixOk, ZonaX0, ZonaX1, LaserW;
    public string Muestra = "";
    /// <summary>Líneas sobre la Peltier, el disipador y el consumo (si el motor las da).</summary>
    public List<string> ResumenElectrico { get; } = new();
    public double[] TInstantanea = Array.Empty<double>();
    public List<float[]> Instantaneas { get; } = new();
    public double TMin = double.PositiveInfinity, TMax = double.NegativeInfinity;

    public static ResultadoTermico Desde(JsonNode j)
    {
        var r = new ResultadoTermico();
        var m = j["malla"]!;
        r.Nx = (int)J.Num(m["nx"]);
        r.Nz = (int)J.Num(m["nz"]);
        r.X0 = J.Num(m["x0_mm"]);
        r.Z0 = J.Num(m["z0_mm"]);
        r.Dx = J.Num(m["dx_mm"]);
        r.Celda = J.Arr(m["pieza"]).Select(x => (int)x).ToArray();
        foreach (var pj in j["piezas"]!.AsArray())
        {
            var s = pj!["series"]!;
            r.Piezas.Add(new PiezaTermica
            {
                Indice = (int)J.Num(pj["indice"]), Nombre = J.Str(pj["nombre"]), Rol = J.Str(pj["rol"]), Material = J.Str(pj["material"]),
                K = J.Num(pj["k_W_mK"]), Rho = J.Num(pj["rho_kg_m3"]), C = J.Num(pj["c_J_kgK"]), Emisividad = J.Num(pj["emisividad"]),
                Difusividad = J.Num(pj["difusividad_mm2_s"]), Area = J.Num(pj["area_seccion_mm2"]), Profundidad = J.Num(pj["profundidad_mm"]),
                Volumen = J.Num(pj["volumen_cm3"]), Masa = J.Num(pj["masa_g"]), CapacidadCalorifica = J.Num(pj["capacidad_calorifica_J_K"]),
                T0 = J.Num(pj["T_inicial_C"]),
                TMedia = J.Arr(s["T_media_C"]), Almacenada = J.Arr(s["energia_almacenada_J"]), Conveccion = J.Arr(s["conveccion_W"]),
                Radiacion = J.Arr(s["radiacion_W"]), Evaporacion = J.Arr(s["evaporacion_W"]), Fuentes = J.Arr(s["fuentes_W"]),
            });
        }
        foreach (var f in j["flujos_entre_piezas"]!.AsArray())
            r.Flujos.Add(new Flujo(J.Str(f!["de"]), J.Str(f["a"]), J.Arr(f["W"])));
        var se = j["series"]!;
        r.T = J.Arr(se["t_s"]);
        r.TContacto = J.Arr(se["T_contacto_C"]);
        r.TSonda = J.Arr(se["T_sonda_C"]);
        r.TLectura = J.Arr(se["T_lectura_termometro_C"]);
        r.Balance = J.Arr(se["balance_energia_J"]);
        r.NDReal = J.Arr(se["nD_real"]);
        r.ND20Est = J.Arr(se["nD20_estimado"]);
        r.BrixEst = J.Arr(se["brix_estimado"]);
        var me = j["medida"]!;
        r.Muestra = J.Str(me["muestra"]);
        r.BrixReal = J.Num(me["brix_real"]);
        r.ND20Real = J.Num(me["nD20_real"]);
        r.TBrixOk = J.Num(me["t_error_brix_menor_0_1_s"], -1);
        r.LaserW = J.Num(me["laser_W_en_muestra"], 0);
        if (j["control"] is JsonObject c && c["corriente_max_A"] != null)
            r.ResumenElectrico.Add($"Peltier: saca {Math.Abs(J.Num(c["potencia_media_final_W"])):0.00} W de calor con {J.Num(c["potencia_electrica_media_final_W"]):0.00} W eléctricos " +
                $"(eficiencia {J.Num(c["eficiencia_final"]):0.00}), hasta {J.Num(c["corriente_max_A"]):0.00} A; " +
                (J.Num(c["fraccion_saturada_final"]) > 0.05 ? $"SATURADA el {100 * J.Num(c["fraccion_saturada_final"]):0} % del final (no llega a la consigna). " : "") +
                $"Disipador a {J.Num(c["T_disipador_final_C"]):0.0} °C.");
        if (j["electronica"] is JsonObject el && J.Num(el["total_W"]) > 0)
            r.ResumenElectrico.Add($"Consumo: electrónica {J.Num(el["electronica_W"]) + J.Num(el["otro_consumo_W"]):0.00} W + driver {J.Num(el["perdidas_driver_W"]):0.00} W + Peltier {J.Num(el["peltier_W"]):0.00} W = " +
                $"{J.Num(el["total_W"]):0.00} W ({J.Num(el["corriente_fuente_A"]):0.00} A de la fuente). Aire junto a la óptica {J.Num(el["calentamiento_aire_C"]):+0.0;-0.0} °C sobre el ambiente.");
        var z = J.Arr(me["zona_contacto_mm"]);
        if (z.Length == 2) (r.ZonaX0, r.ZonaX1) = (z[0], z[1]);
        if (j["instantaneas"] is JsonObject sn)
        {
            r.TInstantanea = J.Arr(sn["t_s"]);
            foreach (var f in sn["T_C"]!.AsArray())
            {
                var a = f!.AsArray();
                var arr = new float[a.Count];
                for (int i = 0; i < arr.Length; ++i)
                {
                    arr[i] = (float)J.Num(a[i]);
                    if (r.Celda[i] < 0) continue;
                    r.TMin = Math.Min(r.TMin, arr[i]);
                    r.TMax = Math.Max(r.TMax, arr[i]);
                }
                r.Instantaneas.Add(arr);
            }
        }
        return r;
    }

    /// <summary>Energía acumulada (J) de una serie de potencia (W) hasta cada instante (trapecios).</summary>
    public double[] Integrar(double[] w)
    {
        var e = new double[w.Length];
        for (int i = 1; i < w.Length; ++i) e[i] = e[i - 1] + 0.5 * (w[i] + w[i - 1]) * (T[i] - T[i - 1]);
        return e;
    }

    /// <summary>Índice de la serie temporal más cercano a t.</summary>
    public int IndiceSerie(double t)
    {
        int k = Array.BinarySearch(T, t);
        if (k < 0) k = Math.Clamp(~k, 0, T.Length - 1);
        return k;
    }
}

// ---- guía de montaje ----------------------------------------------------------------------------
public sealed class PasoMontaje
{
    public string Titulo { get; init; } = "";
    public string Texto { get; init; } = "";
    public string Comprobacion { get; init; } = "";
    public string Precaucion { get; init; } = "";
    public List<string> Piezas { get; init; } = new();
    public string Vista { get; init; } = "Isométrica";
    public bool HayPrecaucion => Precaucion.Length > 0;
    public string PiezasTexto => string.Join(", ", Piezas);
}

public sealed class GuiaMontaje
{
    public string Modelo = "", Resumen = "", Tiempo = "", Plantillas = "";
    public List<string> Herramientas { get; } = new();
    public List<string> Consumibles { get; } = new();
    public List<PasoMontaje> Pasos { get; } = new();

    public static GuiaMontaje? Leer(string archivo)
    {
        if (!System.IO.File.Exists(archivo)) return null;
        var j = JsonNode.Parse(System.IO.File.ReadAllText(archivo))!;
        var g = new GuiaMontaje
        {
            Modelo = J.Str(j["modelo"]), Resumen = J.Str(j["resumen"]), Tiempo = J.Str(j["tiempo"]), Plantillas = J.Str(j["plantillas"]),
        };
        foreach (var h in j["herramientas"]?.AsArray() ?? new JsonArray()) g.Herramientas.Add(J.Str(h));
        foreach (var h in j["consumibles"]?.AsArray() ?? new JsonArray()) g.Consumibles.Add(J.Str(h));
        foreach (var p in j["pasos"]?.AsArray() ?? new JsonArray())
            g.Pasos.Add(new PasoMontaje
            {
                Titulo = J.Str(p!["titulo"]), Texto = J.Str(p["texto"]), Comprobacion = J.Str(p["comprobacion"]),
                Precaucion = J.Str(p["precaucion"]), Vista = J.Str(p["vista"], "Isométrica"),
                Piezas = p["piezas"]?.AsArray().Select(x => J.Str(x)).ToList() ?? new List<string>(),
            });
        return g;
    }
}
