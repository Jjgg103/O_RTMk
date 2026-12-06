using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using Avalonia.Media;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using ORTMk.Modelos;
using ORTMk.Servicios;
using ORTMk.Vistas;

namespace ORTMk;

/// <summary>Pestaña Celda (M3 ultra, si el modelo tiene celda.json): simula con «ortmk celda» la celda de
/// cilindros concéntricos —Peltier y láser, presión de la muestra encerrada y piezoeléctricos— y la
/// explica con cuatro gráficas.</summary>
public partial class MainViewModel
{
    private string RutaCelda => Path.Combine(CarpetaModelo, "celda.json");
    public bool HayCelda => File.Exists(RutaCelda);

    [ObservableProperty] private string _celMuestra = "sacarosa:20";
    [ObservableProperty] private string _celTAmb = "28";
    [ObservableProperty] private string _celTMuestra = "8";
    [ObservableProperty] private string _celDuracion = "900";
    [ObservableProperty] private bool _celEventos = true;
    [ObservableProperty] private string _celTexto = "";
    [ObservableProperty] private List<Serie> _celTemperaturas = new();
    [ObservableProperty] private List<Serie> _celPotencias = new();
    [ObservableProperty] private List<Serie> _celPresion = new();
    [ObservableProperty] private List<Serie> _celError = new();
    [ObservableProperty] private double _celListo = double.NaN;

    public string CelDescripcion =>
        "La muestra queda encerrada en el cilindro interior de cobre, sobre la cara de medida del prisma. Una Peltier, sin " +
        "ventilador, deja el cilindro exterior 1,5 K por debajo de la consigna; dos láseres de 808 nm calientan una banda " +
        "negra del cilindro interior hasta 20,000 °C. Un láser solo puede calentar: por eso la Peltier enfría primero. " +
        "El nitrógeno del hueco aísla los dos cilindros. Al cerrar las válvulas, la presión de la muestra sigue a su " +
        "temperatura (la mide el MS5837) y los piezoeléctricos solo ven los cambios rápidos: golpes y burbujas.";

    private void CargarCelda()
    {
        OnPropertyChanged(nameof(HayCelda));
        CelTemperaturas = new List<Serie>();
        CelPotencias = new List<Serie>();
        CelPresion = new List<Serie>();
        CelError = new List<Serie>();
        CelListo = double.NaN;
        CelTexto = HayCelda ? "Pulse «Simular la celda» (tarda unos 30–60 s: la malla es de 0,25 mm)." : "";
    }

    [RelayCommand]
    private async Task SimularCelda()
    {
        if (!HayCelda) return;
        await Trabajo("Simulando la celda", async () =>
        {
            var args = new List<string> { "celda", "--celda", RutaCelda, "--muestra", CelMuestra.Trim(), "--T-amb", F(Num(CelTAmb, 28)),
                "--T-muestra", F(Num(CelTMuestra, 8)), "--duracion", F(Math.Clamp(Num(CelDuracion, 900), 30, 7200)), "--sin-instantaneas" };
            if (!CelEventos) args.Add("--sin-eventos");
            var j = await Motor.Json(args.ToArray());
            double[] T = j["t_s"]?.AsArray().Select(v => J.Num(v)).ToArray() ?? Array.Empty<double>();
            var s = j["series"]!;
            double[] Arr(string k, double f = 1) => s[k]?.AsArray().Select(v => J.Num(v) * f).ToArray() ?? Array.Empty<double>();
            CelTemperaturas = new List<Serie>
            {
                new("termistor interior (lectura)", Color.FromRgb(214, 39, 40), T, Arr("T_lectura_interior")),
                new("muestra sobre el prisma", Color.FromRgb(44, 160, 44), T, Arr("T_contacto")),
                new("prisma", Color.FromRgb(31, 119, 180), T, Arr("T_prisma")),
                new("cilindro exterior", Color.FromRgb(148, 103, 189), T, Arr("T_exterior")),
            };
            CelPotencias = new List<Serie>
            {
                new("láser (óptica, W)", Color.FromRgb(214, 39, 40), T, Arr("laser_W")),
                new("Peltier: calor al cilindro (W)", Color.FromRgb(31, 119, 180), T, Arr("peltier_W")),
                new("Peltier: eléctrica (W)", Color.FromRgb(140, 86, 75), T, Arr("peltier_electrica_W"), true),
            };
            var P = Arr("P_lectura_hPa");
            double p0 = P.Length > 0 ? P[0] : 0;
            CelPresion = new List<Serie>
            {
                new("presión de la muestra − inicial (hPa, MS5837)", Color.FromRgb(23, 190, 207), T, P.Select(x => x - p0).ToArray()),
                new("piezoeléctricos (mV)", Color.FromRgb(188, 189, 34), T, Arr("piezo_mV")),
            };
            CelError = new List<Serie>
            {
                new("error de la medida (°Bx) si se midiera en ese instante", Color.FromRgb(214, 39, 40), T, Arr("error_brix")),
            };
            var r = j["resumen"]!;
            CelListo = J.Num(r["t_lista_s"]);
            var ci = CultureInfo.GetCultureInfo("es-ES");
            var sb = new StringBuilder();
            sb.AppendLine(string.Format(ci, "Muestra {0:0} µL, entra a {1:0.0} °C tras el serpentín.", J.Num(r["volumen_muestra_uL"]), J.Num(r["T_muestra_entrada_C"])));
            sb.AppendLine(J.Num(r["t_lista_s"]) >= 0
                ? string.Format(ci, "Lista para medir (error < 0,005 °Bx) a los {0:0} s.", J.Num(r["t_lista_s"]))
                : "No llega a ±0,005 °Bx en el tiempo simulado.");
            sb.AppendLine("En el último 20 % de la simulación:");
            sb.AppendLine(string.Format(ci, "  · muestra − termistor: {0:+0.0000;−0.0000} °C; estabilidad {1:0.00} mK", J.Num(r["gradiente_contacto_termistor_C"]), J.Num(r["estabilidad_contacto_mK"])));
            sb.AppendLine(string.Format(ci, "  · prisma − consigna: {0:+0.000;−0.000} °C", J.Num(r["desfase_prisma_C"])));
            sb.AppendLine(string.Format(ci, "  · láser {0:0} mW; Peltier {1:0.00} W eléctricos; disipador a {2:0.0} °C; consumo total {3:0.00} W",
                1000 * J.Num(r["laser_medio_W"]), J.Num(r["peltier_electrica_media_W"]), J.Num(r["disipador_C"]), J.Num(r["consumo_total_W"])));
            sb.AppendLine(string.Format(ci, "  · presión de la muestra {0:0.0} hPa (σ {1:0.000} hPa); dn/dP = {2:0.0e0} por bar",
                J.Num(r["presion_media_hPa"]), J.Num(r["presion_std_hPa"]), J.Num(r["dn_dP_por_bar"])));
            if (J.Num(r["laser_saturado_frac"]) > 0.01 || J.Num(r["peltier_saturada_frac"]) > 0.01)
                sb.AppendLine(string.Format(ci, "  · ¡saturación! láser {0:0%} del tiempo, Peltier {1:0%}", J.Num(r["laser_saturado_frac"]), J.Num(r["peltier_saturada_frac"])));
            var det = j["piezo_detecciones"]?.AsArray();
            if (det != null && det.Count > 0)
            {
                sb.AppendLine("Transitorios que detectan los piezoeléctricos:");
                foreach (var d in det)
                    sb.AppendLine(string.Format(ci, "  · {0:0.0} s: {1}", J.Num(d!["t_s"]), J.Str(d["evento"], "sin evento declarado")));
            }
            CelTexto = sb.ToString().TrimEnd();
        });
    }
}
