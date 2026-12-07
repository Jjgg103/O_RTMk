using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using Avalonia.Media;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using ORTMk.Modelos;
using ORTMk.Servicios;
using ORTMk.Vistas;

namespace ORTMk;

/// <summary>Pestañas que dependen del modelo: Electrónica (si hay electronica.json), Sensor (si el diseño
/// tiene sensor de línea), Costes (si hay costes.json) y Celda (si hay celda.json, MainViewModel.Celda.cs).</summary>
public partial class MainViewModel
{
    private string CarpetaModelo => Path.GetDirectoryName(RutaDiseno) ?? ".";

    // ---- Escenario térmico del modelo (escenario_*.json): electrónica, disipador, mejillas ----
    [ObservableProperty] private bool _terElectronica = true;
    [ObservableProperty] private string _terAireKW = "";
    [ObservableProperty] private string _terDisipadorKW = "";
    private string? RutaEscenarioModelo => Directory.Exists(CarpetaModelo) ? Directory.GetFiles(CarpetaModelo, "escenario*.json").OrderBy(x => x).FirstOrDefault() : null;
    public bool HayEscenarioModelo => RutaEscenarioModelo != null;

    private void LeerEscenarioModelo()
    {
        OnPropertyChanged(nameof(HayEscenarioModelo));
        var ruta = RutaEscenarioModelo;
        if (ruta == null) return;
        var j = JsonNode.Parse(File.ReadAllText(ruta))!;
        TerAireKW = J.Num(j["calentamiento_aire_K_W"], 0).ToString("0.##", System.Globalization.CultureInfo.InvariantCulture);
        var dis = j["fuentes"]?.AsArray().FirstOrDefault(f => J.Str(f?["tipo"]) == "disipador");
        TerDisipadorKW = dis == null ? "" : J.Num(dis["valor"]).ToString("0.##", System.Globalization.CultureInfo.InvariantCulture);
    }

    /// <summary>Añade al escenario de la interfaz lo que el modelo define en su escenario: calor de la electrónica,
    /// disipador con su resistencia térmica, resistencias de contacto, mejillas y temperaturas iniciales.</summary>
    private void AplicarEscenarioModelo(JsonObject e, JsonArray fuentes)
    {
        var ruta = RutaEscenarioModelo;
        if (ruta == null) return;
        var j = JsonNode.Parse(File.ReadAllText(ruta))!.AsObject();
        foreach (var k in new[] { "mejillas", "contacto_mejillas_m2K_W", "T_iniciales_C", "retardo_aire_s", "tension_fuente_V" })
            if (j[k] != null) e[k] = j[k]!.DeepClone();
        if (j["resistencias_contacto_m2K_W"] is JsonObject rc)
        {
            var mio = e["resistencias_contacto_m2K_W"] as JsonObject ?? new JsonObject();
            foreach (var (k, v) in rc)
                if (mio[k] == null) mio[k] = v!.DeepClone();
            e["resistencias_contacto_m2K_W"] = mio;
        }
        foreach (var f in j["fuentes"]?.AsArray() ?? new JsonArray())
        {
            var c = f!.DeepClone().AsObject();
            if (J.Str(c["tipo"]) == "disipador" && double.TryParse(TerDisipadorKW, System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out var rs) && rs > 0)
                c["valor"] = rs;
            fuentes.Add(c);
        }
        if (TerElectronica && j["electronica_desde"] != null)
        {
            e["electronica_desde"] = Path.GetFullPath(Path.Combine(Path.GetDirectoryName(ruta)!, J.Str(j["electronica_desde"])));
            e["calentamiento_aire_K_W"] = Num(TerAireKW, J.Num(j["calentamiento_aire_K_W"], 0));
        }
    }

    // ---- comparación con refractómetros comerciales ------------------------------------------------
    public Comparacion? Comparacion { get; private set; }
    public bool HayComparacion => Comparacion != null;
    [ObservableProperty] private List<ReferenciaComercial> _referenciasComerciales = new();
    [ObservableProperty] private ReferenciaComercial? _referenciaSel;
    [ObservableProperty] private List<FilaComparacion> _filasComparacion = new();
    [ObservableProperty] private string _resumenComparacion = "";
    [ObservableProperty] private string _tituloComparacion = "";

    partial void OnReferenciaSelChanged(ReferenciaComercial? value)
    {
        if (Comparacion == null || value == null)
        {
            FilasComparacion = new List<FilaComparacion>();
            ResumenComparacion = "";
            return;
        }
        var f = Comparacion.Filas(value);
        FilasComparacion = f;
        int v = f.Count(x => x.Veredicto > 0), d = f.Count(x => x.Veredicto < 0), i = f.Count - v - d;
        string nombre = ModeloSel?.Nombre ?? Diseno?.Modelo ?? "El modelo";
        TituloComparacion = $"{nombre} frente a: {value.Nombre}";
        ResumenComparacion = value.Descripcion + "\n\n" +
            $"{v} ventajas (verde), {d} desventajas (rojo) y {i} igualadas (sin color).\n\n" +
            "Cómo se decide: en los números, el modelo gana o pierde si la diferencia pasa de una tolerancia (precio 40 %, exactitud y resolución 25 %, tiempo 30 %, muestra 50 %, rango 10 %); por debajo quedan igualados. Lo demás se compara por niveles. Pase el ratón por una fila para ver de dónde sale el dato.\n\n" +
            "Fuentes: " + string.Join(" ", Comparacion.Fuentes);
    }

    private void CargarExtrasModelo()
    {
        LeerEscenarioModelo();
        Electronica = Electronica.Leer(Path.Combine(CarpetaModelo, "electronica.json"));
        ComponentesElec = Electronica?.Componentes ?? new List<ComponenteElectronico>();
        ConexionesElec = Electronica?.Conexiones ?? new List<ConexionElectronica>();
        ConexionSel = null;
        ComponenteSel = ComponentesElec.FirstOrDefault();
        CadenaElec = Electronica == null ? "" : Electronica.Resumen + "\n\n" +
            string.Join("\n", Electronica.Cadena.Select((t, i) => $"{i + 1}. {t}"));

        Costes = CostesModelo.Leer(Path.Combine(CarpetaModelo, "costes.json"));
        VariantesCoste = Costes?.Variantes ?? new List<VarianteCoste>();
        VarianteSel = VariantesCoste.FirstOrDefault();

        Comparacion = Comparacion.Leer(Path.Combine(Path.GetDirectoryName(CarpetaModelo) ?? ".", "comparacion_refractometros.json"), Path.GetFileName(CarpetaModelo));
        ReferenciasComerciales = Comparacion?.Referencias ?? new List<ReferenciaComercial>();
        ReferenciaSel = ReferenciasComerciales.FirstOrDefault();
        OnPropertyChanged(nameof(HayComparacion));

        HayDetector = Diseno?.DetectorPixeles > 0;
        SenEsInstrumento = Diseno?.HayInstrumento ?? false;
        OnPropertyChanged(nameof(SenTituloGrafica));
        OnPropertyChanged(nameof(SenDescripcion));
        SenSeries = new List<Serie>();
        SenZoom = new List<Serie>();
        SenBorde = double.NaN;
        SenTexto = HayDetector ? "Pulse «Simular el sensor»." : "";
        OnPropertyChanged(nameof(HayElectronica));
        OnPropertyChanged(nameof(HayCostes));
        CargarCelda();
    }

    // ---- Electrónica ----
    [ObservableProperty] private Electronica? _electronica;
    [ObservableProperty] private List<ComponenteElectronico> _componentesElec = new();
    [ObservableProperty] private List<ConexionElectronica> _conexionesElec = new();
    [ObservableProperty] private ComponenteElectronico? _componenteSel;
    [ObservableProperty] private ConexionElectronica? _conexionSel;
    [ObservableProperty] private string _cadenaElec = "";
    [ObservableProperty] private string _tituloElec = "";
    [ObservableProperty] private string _textoElec = "";
    [ObservableProperty] private IReadOnlyList<string> _resaltarElec = new List<string>();
    public bool HayElectronica => Electronica != null;

    partial void OnComponenteSelChanged(ComponenteElectronico? value)
    {
        if (value == null) return;
        ConexionSel = null;
        var e = Electronica!;
        var cons = e.Conexiones.Where(x => x.De == value.Id || x.A == value.Id).ToList();
        TituloElec = value.Nombre;
        TextoElec = string.Join("\n\n", new[]
        {
            "Qué hace: " + value.QueHace,
            "Por qué hace falta: " + value.PorQue,
            "Dónde va: " + value.Donde,
            value.Alimentacion is "" or "—" ? "" : "Alimentación: " + value.Alimentacion,
            value.Pines.Count == 0 ? "" : "Conexiones y pines:\n" + string.Join("\n", value.Pines.Select(p => "  • " + p)),
            cons.Count == 0 ? "" : "Cables:\n" + string.Join("\n", cons.Select(x => $"  {x.Numero}. {x.Senal} ({(x.De == value.Id ? "hacia " + x.NombreA : "desde " + x.NombreDe)})")),
        }.Where(t => t.Length > 0));
        ResaltarElec = value.Grupos.Concat(cons.Select(x => x.Cable)).ToList();
    }

    partial void OnConexionSelChanged(ConexionElectronica? value)
    {
        if (value == null) return;
        var e = Electronica!;
        TituloElec = $"Cable {value.Numero}: {value.Senal}";
        TextoElec = $"De: {value.NombreDe}\nA: {value.NombreA}\nTipo: {value.Tipo}\n\n{value.Explicacion}\n\n" +
                    "En la vista 3D aparecen el cable y los dos componentes que une.";
        ResaltarElec = new[] { value.Cable }.Concat(e.Buscar(value.De)?.Grupos ?? new List<string>())
            .Concat(e.Buscar(value.A)?.Grupos ?? new List<string>()).ToList();
    }

    // ---- Sensor de línea ----
    [ObservableProperty] private bool _hayDetector;
    [ObservableProperty] private string _senMuestra = "sacarosa:20";
    [ObservableProperty] private string _senT = "20";
    [ObservableProperty] private string _senEnsayos = "100";
    [ObservableProperty] private string _senLecturas = "16";
    [ObservableProperty] private bool _senVibracion = true;
    [ObservableProperty] private List<Serie> _senSeries = new();
    [ObservableProperty] private List<Serie> _senZoom = new();
    [ObservableProperty] private string _senTexto = "";
    [ObservableProperty] private double _senBorde = double.NaN;
    /// <summary>Sensor del instrumento de luz reflejada (M3): LED, sin moteado, con método de borde a elegir.</summary>
    [ObservableProperty] private bool _senEsInstrumento;
    [ObservableProperty] private string _senMetodo = "modelo";
    public List<string> MetodosBorde { get; } = new() { "modelo", "gradiente", "umbral" };
    public string SenDescripcion => SenEsInstrumento
        ? "El motor simula la luz del LED filtrado a 589,3 nm que se refleja en la cara de medida (Fresnel, reflexión total por " +
          "encima del ángulo crítico, transmisión de las caras del prisma), la lente y los 3648 píxeles del TCD1304 con su ruido " +
          "(disparo, oscuridad, lectura y conversor de 12 bits). Cada ensayo promedia las lecturas de la muestra, del prisma seco " +
          "(referencia) y de la oscuridad, y busca el borde con el método elegido; se repite muchas veces para ver cuánto baila."
        : "El motor simula 60 001 rayos hasta el sensor, el ruido de cada píxel, el moteado del láser y el promedio de varias lecturas, " +
          "y busca el borde muchas veces para ver cuánto baila.";
    public string SenTituloGrafica => $"Cociente muestra / referencia en los {Diseno?.DetectorPixeles ?? 0} píxeles";

    partial void OnSenEsInstrumentoChanged(bool value)
    {
        OnPropertyChanged(nameof(SenDescripcion));
        OnPropertyChanged(nameof(SenTituloGrafica));
    }

    [RelayCommand]
    private async Task SimularSensor()
    {
        if (!HayDetector) return;
        await Trabajo("Simulando el sensor", async () =>
        {
            var args = new List<string> { "detector", "--diseno", RutaDiseno, "--muestra", SenMuestra.Trim(), "--T", F(Num(SenT, 20)),
                "--ensayos", F(Math.Clamp(Num(SenEnsayos, 100), 5, 1000)), "--lecturas", F(Math.Clamp(Num(SenLecturas, 16), 1, 256)), "--perfiles" };
            if (SenEsInstrumento) args.AddRange(new[] { "--metodo", SenMetodo });
            else if (!SenVibracion) args.Add("--moteado-fijo");
            var j = await Motor.Json(args.ToArray());
            if (!(j["ok"]?.GetValue<bool>() ?? false))
            {
                SenTexto = "El borde no cae en el sensor: " + J.Str(j["mensaje"]);
                SenSeries = new List<Serie>();
                SenZoom = new List<Serie>();
                return;
            }
            double[] Arr(string k) => j[k]?.AsArray().Select(v => J.Num(v)).ToArray() ?? Array.Empty<double>();
            var ideal = Arr("cociente_ideal");
            var ruido = Arr("cociente_ruido");
            var px = Enumerable.Range(0, ideal.Length).Select(i => (double)i).ToArray();
            double eT = J.Num(j["borde_verdadero_px"]), eM = J.Num(j["borde_medio_px"]), sd = J.Num(j["sigma_borde_px"]);
            double dn = Math.Abs(J.Num(j["dn_dpx"]));
            SenBorde = eT;
            string conRuido = SenEsInstrumento ? $"con ruido (una medida de {Num(SenLecturas, 16):0} lecturas)" : "con ruido y moteado (una medida)";
            SenSeries = new List<Serie>
            {
                new(conRuido, Color.FromRgb(150, 155, 165), px, ruido),
                new("sin ruido", Color.FromRgb(214, 39, 40), px, ideal),
            };
            int k0 = Math.Max(0, (int)eT - 120), k1 = Math.Min(ideal.Length, (int)eT + 120);
            var zx = px[k0..k1];
            SenZoom = new List<Serie>
            {
                new(SenEsInstrumento ? "con ruido" : "con ruido y moteado", Color.FromRgb(150, 155, 165), zx, ruido[k0..k1]),
                new("sin ruido", Color.FromRgb(214, 39, 40), zx, ideal[k0..k1]),
            };
            if (SenEsInstrumento)
            {
                SenTexto = TextoSensorInstrumento(j, eT, eM, sd, dn, ideal.Length);
                return;
            }
            double dB = dn * sd / 1.45e-3;  // la sacarosa cambia n en unos 1,45·10⁻³ por °Bx cerca del 20 %
            SenTexto = string.Join("\n", new[]
            {
                $"Ángulo crítico en el píxel {eT:0.0} de {ideal.Length}",
                $"Borde medido: {eM:0.00} ± {sd:0.00} px ({J.Num(j["ensayos"]):0} ensayos, {J.Num(j["fallos"]):0} fallos)",
                $"Sesgo del método: {J.Num(j["borde_sin_ruido_px"]) - eT:+0.00;-0.00} px (lo cancela el cero con agua)",
                $"Anchura del borde (10–90 %): {J.Num(j["anchura_borde_px"]):0} px",
                $"Sensibilidad: {dn:0.00e0} de índice por píxel → σ(n) = {dn * sd:0.0e0} (≈ ±{dB:0.000} °Bx)",
                $"Señal en la meseta: {J.Num(j["senal_e"]):0} electrones; relación señal/ruido por lectura {J.Num(j["snr_lectura"]):0}",
                "",
                SenVibracion
                    ? "Con el motor de vibración, el moteado cambia en cada lectura y se promedia. Desmarque la casilla para ver qué pasa sin él."
                    : "Sin el motor de vibración, el moteado es el mismo en las 16 lecturas: no se promedia y el borde baila varios píxeles.",
            });
        });
    }

    /// <summary>Resultado del sensor del M3: el motor convierte cada lectura en índice, así que da n ± σ y el error.</summary>
    private string TextoSensorInstrumento(System.Text.Json.Nodes.JsonNode j, double eT, double eM, double sd, double dn, int pixeles)
    {
        double nV = J.Num(j["n_verdadero"]), nM = J.Num(j["n_medio"]), sn = J.Num(j["sigma_n"]);
        double bM = J.Num(j["brix_medio"]), sb = J.Num(j["sigma_brix"]);
        double sesgo = J.Num(j["borde_sin_ruido_px"]) - eT;
        var rango = j["rango_n"]?.AsArray().Select(v => J.Num(v)).ToArray() ?? Array.Empty<double>();
        string metodo = J.Str(j["metodo"]);
        bool azucar = SenMuestra.Trim().StartsWith("sacarosa", StringComparison.OrdinalIgnoreCase) && double.IsFinite(bM);
        var l = new List<string>
        {
            $"Ángulo crítico en el píxel {eT:0.0} de {pixeles}" + (rango.Length == 2 ? $" (el sensor cubre n = {rango[0]:0.0000}–{rango[1]:0.0000})" : ""),
            $"Borde medido: {eM:0.000} ± {sd:0.000} px ({J.Num(j["ensayos"]):0} ensayos de {J.Num(j["lecturas"]):0} lecturas, {J.Num(j["fallos"]):0} fallos)",
            $"Sesgo del método «{metodo}»: {sesgo:+0.00;-0.00} px" + (Math.Abs(sesgo) > 0.5 ? " (lo cancela la calibración con patrones)" : " (el ajuste del modelo no tiene sesgo)"),
            $"Índice medido: {nM:0.000000} ± {sn:0.0e0} (verdadero {nV:0.000000}; error {nM - nV:+0.0e0;-0.0e0})",
            azucar ? $"°Brix: {bM:0.000} ± {sb:0.000}" : $"Equivale a ±{sn / 1.45e-3:0.0000} °Bx en sacarosa al 20 %",
            $"Anchura del borde (10–90 %): {J.Num(j["anchura_borde_px"]):0} px · sensibilidad {dn:0.00e0} de índice por píxel",
            $"Señal junto al borde: {J.Num(j["senal_e"]):0} electrones por lectura; relación señal/ruido {J.Num(j["snr_lectura"]):0}",
            "",
            metodo switch
            {
                "modelo" => "«modelo» ajusta la curva de reflexión completa que predice la física (Fresnel, espectro del LED, desenfoque) al cociente medido: aprovecha todos los píxeles del borde y no tiene sesgo. Es lo que permite U = ±0,02 °Bx.",
                "gradiente" => "«gradiente» toma el punto de máxima pendiente del cociente suavizado: es sencillo, pero el borde no es un escalón y el máximo cae unos píxeles antes del ángulo crítico; la calibración lo corrige, no el ruido.",
                _ => "«umbral» toma el punto donde el cociente cruza la mitad entre las dos mesetas: el más sencillo y el más sensible a la forma del borde y al ruido.",
            },
            "Aquí no hay moteado: la luz del LED no es coherente, así que no hace falta motor de vibración. El ruido que queda es el del sensor y se reduce promediando lecturas (σ ∝ 1/√lecturas).",
            "Compare la incertidumbre total en la pestaña Costes: el sensor aporta solo una parte; la temperatura y la calibración pesan tanto como él.",
        };
        return string.Join("\n", l);
    }

    // ---- Costes ----
    [ObservableProperty] private CostesModelo? _costes;
    [ObservableProperty] private List<VarianteCoste> _variantesCoste = new();
    [ObservableProperty] private VarianteCoste? _varianteSel;
    [ObservableProperty] private List<PartidaCoste> _partidasCoste = new();
    [ObservableProperty] private string _resumenCoste = "";
    public bool HayCostes => Costes != null;

    partial void OnVarianteSelChanged(VarianteCoste? value)
    {
        var c = Costes;
        if (c == null) return;
        var ps = c.De(value).ToList();
        PartidasCoste = ps;
        double lo = ps.Sum(p => p.Cantidad * p.Min), hi = ps.Sum(p => p.Cantidad * p.Max);
        var grupos = ps.GroupBy(p => p.Grupo).Select(g => (g.Key, lo: g.Sum(p => p.Cantidad * p.Min), hi: g.Sum(p => p.Cantidad * p.Max)))
            .OrderByDescending(g => g.hi).ToList();
        var lineas = new List<string>
        {
            $"{value?.Nombre ?? c.Nombre}: {lo:0}–{hi:0} € (típico {(lo + hi) / 2:0} €)",
            c.EurCop > 0 ? $"En pesos colombianos: {CostesModelo.Cop(lo * c.EurCop)}–{CostesModelo.Cop(hi * c.EurCop)} (típico {CostesModelo.Cop((lo + hi) / 2 * c.EurCop)})" : "",
            c.Colombia.TryGetValue(value?.Clave ?? "", out var co)
                ? $"Comprando desde Colombia: {CostesModelo.Cop(co.min)}–{CostesModelo.Cop(co.max)} ({co.pedidos} pedido{(co.pedidos == 1 ? "" : "s")} al extranjero con envío, IVA del 19 % y arancel si toca)"
                : "",
            $"Incertidumbre U(k = 2) = ±{(value?.U ?? c.U):0.00#} °Bx (sacarosa al 20 %)",
            "",
            "Por grupos:",
        };
        lineas.AddRange(grupos.Select(g => $"  {g.Key}: {g.lo:0}–{g.hi:0} €" + (c.EurCop > 0 ? $"  ({CostesModelo.Cop(g.lo * c.EurCop)}–{CostesModelo.Cop(g.hi * c.EurCop)})" : "")));
        if (!string.IsNullOrEmpty(c.Dominante)) lineas.AddRange(new[] { "", "Lo que más pesa en la incertidumbre: " + c.Dominante });
        if (c.Sensibilidad.Count > 0)
        {
            lineas.Add("");
            lineas.Add("Qué aporta cada pieza (U al quitarla):");
            lineas.AddRange(c.Sensibilidad.Select(s => $"  {s.Caso}: ±{s.U:0.00} °Bx" + (s.Ahorro1 > 0 ? $" (ahorra {s.Ahorro0:0}–{s.Ahorro1:0} €)" : "")));
        }
        lineas.AddRange(new[] { "", "Precios de diciembre de 2026, con IVA y sin envío: estimaciones de catálogo, no presupuestos." });
        if (c.EurCop > 0)
            lineas.Add($"Pesos colombianos: conversión directa a {c.EurCop:#,0} COP/€ ({c.FechaCambio}). «Comprando desde Colombia» quita el IVA europeo a lo importado y suma el envío según el origen (EE. UU., China o la UE), arancel de 0–10 % si el pedido pasa de 200 USD e IVA del 19 %: desde EE. UU. solo por encima de 200 USD (TLC), desde China y la UE desde el primer dólar (art. 428 j del Estatuto Tributario; el Decreto 1474 de 2025 cayó con la Sentencia C-079 de 2026). Lo de ferretería, tienda de electrónica o mecanizado, al precio convertido. Supuestos en modelos/importacion_colombia.json: un orden de magnitud, no un cálculo aduanero.");
        ResumenCoste = string.Join("\n", lineas);
    }
}
