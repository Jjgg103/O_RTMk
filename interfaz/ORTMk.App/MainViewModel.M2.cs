using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Avalonia.Media;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using ORTMk.Modelos;
using ORTMk.Servicios;
using ORTMk.Vistas;

namespace ORTMk;

/// <summary>Pestañas que dependen del modelo: Electrónica (si hay electronica.json), Sensor (si el diseño
/// tiene sensor de línea) y Costes (si hay costes.json).</summary>
public partial class MainViewModel
{
    private string CarpetaModelo => Path.GetDirectoryName(RutaDiseno) ?? ".";

    private void CargarExtrasModelo()
    {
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

        HayDetector = Diseno?.DetectorPixeles > 0;
        SenSeries = new List<Serie>();
        SenTexto = HayDetector ? "Pulse «Simular el sensor»." : "";
        OnPropertyChanged(nameof(HayElectronica));
        OnPropertyChanged(nameof(HayCostes));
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

    [RelayCommand]
    private async Task SimularSensor()
    {
        if (!HayDetector) return;
        await Trabajo("Simulando el sensor", async () =>
        {
            var args = new List<string> { "detector", "--diseno", RutaDiseno, "--muestra", SenMuestra.Trim(), "--T", F(Num(SenT, 20)),
                "--ensayos", F(Math.Clamp(Num(SenEnsayos, 100), 5, 1000)), "--lecturas", F(Math.Clamp(Num(SenLecturas, 16), 1, 256)), "--perfiles" };
            if (!SenVibracion) args.Add("--moteado-fijo");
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
            SenSeries = new List<Serie>
            {
                new("con ruido y moteado (una medida)", Color.FromRgb(150, 155, 165), px, ruido),
                new("sin ruido", Color.FromRgb(214, 39, 40), px, ideal),
            };
            int k0 = Math.Max(0, (int)eT - 120), k1 = Math.Min(ideal.Length, (int)eT + 120);
            var zx = px[k0..k1];
            SenZoom = new List<Serie>
            {
                new("con ruido y moteado", Color.FromRgb(150, 155, 165), zx, ruido[k0..k1]),
                new("sin ruido", Color.FromRgb(214, 39, 40), zx, ideal[k0..k1]),
            };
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
            $"Incertidumbre U(k = 2) = ±{(value?.U ?? c.U):0.00} °Bx (sacarosa al 20 %)",
            "",
            "Por grupos:",
        };
        lineas.AddRange(grupos.Select(g => $"  {g.Key}: {g.lo:0}–{g.hi:0} €"));
        if (!string.IsNullOrEmpty(c.Dominante)) lineas.AddRange(new[] { "", "Lo que más pesa en la incertidumbre: " + c.Dominante });
        if (c.Sensibilidad.Count > 0)
        {
            lineas.Add("");
            lineas.Add("Qué aporta cada pieza (U al quitarla):");
            lineas.AddRange(c.Sensibilidad.Select(s => $"  {s.Caso}: ±{s.U:0.00} °Bx" + (s.Ahorro1 > 0 ? $" (ahorra {s.Ahorro0:0}–{s.Ahorro1:0} €)" : "")));
        }
        lineas.AddRange(new[] { "", "Precios de diciembre de 2026, con IVA y sin envío: estimaciones de catálogo, no presupuestos." });
        ResumenCoste = string.Join("\n", lineas);
    }
}
