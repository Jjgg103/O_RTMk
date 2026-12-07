using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using Avalonia.Media;
using Avalonia.Threading;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using ORTMk.Modelos;
using ORTMk.Servicios;
using ORTMk.Vistas;

namespace ORTMk;

public sealed record FilaPieza(string Nombre, string Rol, string Material, string K, string Rho, string C, string Difusividad,
    string Masa, string Capacidad, IBrush Muestra, string Descripcion);

public sealed record FilaTermica(string Pieza, string Material, string Masa, string Capacidad, string T0, string TAhora, string Energia,
    string Perdidas, string Tau);

public sealed record FilaFlujo(string Par, string Ahora, string Acumulado);

public sealed record FilaIncertidumbre(string Fuente, string Valor, double Ancho, string Nota);

public sealed record MaterialTermico(string Nombre, double K, double Rho, double C, double Emisividad);

public partial class MainViewModel : ObservableObject
{
    private static readonly CultureInfo Inv = CultureInfo.InvariantCulture;

    private static double Num(string? s, double def)
    {
        if (string.IsNullOrWhiteSpace(s)) return def;
        return double.TryParse(s.Trim().Replace(',', '.'), NumberStyles.Float, Inv, out var v) ? v : def;
    }

    private static string F(double v) => v.ToString("R", Inv);

    public MainViewModel()
    {
        _rutaDiseno = Motor.DisenoPorDefecto ?? "";
        _modelos = Motor.ModelosDisponibles().Select(m => new ModeloDisponible(m.Nombre, m.Ruta)).ToList();
        (_temaSel, _acentoSel) = Tema.Leer();
        Dispatcher.UIThread.Post(async () => await Iniciar());
        _reloj = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(120) };
        _reloj.Tick += (_, _) =>
        {
            if (Termico == null || InstantaneaMax <= 0) return;
            Instantanea = Instantanea >= InstantaneaMax ? 0 : Instantanea + 1;
        };
    }

    private async Task Iniciar()
    {
        try
        {
            var mats = await Motor.Json("materiales");
            Materiales = mats.AsArray().Select(m => new MaterialTermico(J.Str(m!["nombre"]), J.Num(m["k_W_mK"]), J.Num(m["rho_kg_m3"]),
                J.Num(m["c_J_kgK"]), J.Num(m["emisividad"]))).ToList();
        }
        catch (Exception e)
        {
            Estado = "No se pudo usar el motor: " + e.Message + $"  (ruta: {Motor.Ejecutable}; defina ORTMK_ENGINE)";
            return;
        }
        if (File.Exists(RutaDiseno)) await CargarDiseno(RutaDiseno);
        else Estado = "Abra un diseno.json exportado del CAD.";
    }

    // ---- general ----
    [ObservableProperty] private string _estado = "Iniciando…";
    [ObservableProperty] private bool _ocupado;
    [ObservableProperty] private string _rutaDiseno;
    [ObservableProperty] private List<ModeloDisponible> _modelos;
    [ObservableProperty] private string _titulo = "O_RTMk — refractómetro casero";
    [ObservableProperty] private ModeloDisponible? _modeloSel;

    partial void OnModeloSelChanged(ModeloDisponible? value)
    {
        if (value != null && !MismaRuta(value.Ruta, RutaDiseno)) _ = CargarDiseno(value.Ruta);
    }

    private static bool MismaRuta(string a, string b) =>
        string.Equals(Path.GetFullPath(a), Path.GetFullPath(b), StringComparison.Ordinal);
    [ObservableProperty] private Diseno? _diseno;
    /// <summary>Las pestañas Óptica, Térmico y Medida calculan con el diseño de láser (M1, M2).</summary>
    public bool EsLaser => Diseno?.EsLaser ?? true;
    /// <summary>Instrumento de luz reflejada con su óptica en el diseño (M3).</summary>
    public bool EsInstrumento => Diseno?.HayInstrumento ?? false;
    /// <summary>Pestaña Óptica: modelos de láser (abanico hasta la regla o el sensor) e instrumento (LED, lente y sensor).</summary>
    public bool HayOptica => EsLaser || EsInstrumento;

    // ---- textos que dependen de si el modelo lee el borde en una regla (M1) o en un sensor de línea (M2) ----
    /// <summary>Modelo de láser con sensor de línea en lugar de pantalla con regla.</summary>
    public bool ConSensor => EsLaser && Diseno?.DetectorPixeles > 0;
    public string TextoVerTodo => ConSensor ? "Ver láser y sensor" : "Ver láser y pantalla";
    public string TextoVerTodoCompleto => EsInstrumento ? "Ver LED, lente y sensor" : ConSensor ? "Ver láser y sensor completos" : "Ver láser y pantalla completos";
    public string OptTituloPerfil => EsInstrumento ? "Lo que ve el sensor: irradiancia y cociente con el prisma seco en los píxeles"
        : ConSensor ? "Perfil de intensidad a lo largo del sensor de línea" : "Perfil de intensidad sobre la regla de la pantalla";
    public string OptEjePerfil => EsInstrumento ? "píxel" : ConSensor ? "s (mm a lo largo del sensor)" : "s (mm en la regla)";
    public string OptExplicacion => EsInstrumento
        ? "El LED ámbar, con su difusor y el filtro de 589,3 nm, ilumina la cara de medida desde dentro del prisma con un abanico de ángulos. Por encima del ángulo crítico la luz se refleja entera (reflexión total); por debajo, buena parte pasa a la muestra y se pierde. La luz reflejada sale por la otra cara y la lente, enfocada a infinito, lleva cada ángulo a un píxel del sensor: el borde claro/oscuro cae en un píxel que depende del índice de la muestra. El abanico se dibuja con el color de la luz (ámbar, 589 nm) y la potencia que llega por cada ángulo (más opaco donde se refleja más); más claros, los ángulos que no caen en el sensor. Debajo, la irradiancia en cada píxel y el cociente con el prisma seco, que es lo que analiza el motor."
        : ConSensor
        ? "El láser, abierto en abanico por la varilla, ilumina la cara de medida (raya amarilla) con muchos ángulos. Lo que llega más inclinado que el ángulo crítico se refleja totalmente; lo menos inclinado pasa en gran parte a la muestra. Sobre el sensor de línea aparece un quiebre claro/oscuro cuya posición (en mm, o en píxeles de 8 µm) depende del índice de la muestra; el ruido y el moteado se simulan en la pestaña Sensor. El abanico se dibuja como una lámina de luz del color del láser (rojo, 650 nm), más opaca donde llega más potencia al sensor y más clara donde la luz se pierde."
        : "El láser, abierto en abanico por la varilla, ilumina la cara de medida (raya amarilla) con muchos ángulos. Lo que llega más inclinado que el ángulo crítico se refleja totalmente; lo menos inclinado pasa en gran parte a la muestra. En la pantalla aparece un quiebre claro/oscuro cuya posición en la regla depende del índice de la muestra. El abanico se dibuja como una lámina de luz del color del láser (rojo, 650 nm), más opaca donde llega más potencia a la pantalla y más clara donde la luz se pierde.";
    private string Donde => ConSensor ? "mm en el sensor" : "mm";
    public string EtqBordeAgua => $"Borde con agua ({Donde})";
    public string EtqBordeMuestra => $"Borde con la muestra ({Donde})";
    public string EtqBordePatron => $"Borde del patrón ({Donde})";
    public string MedConsejo => ConSensor
        ? "Con sensor de línea, la posición del borde la da el detector (pestaña Sensor: ±0,6 px con el motor de vibración, unas centésimas de mm), así que aquí manda la temperatura: la NTC calibrada y la Peltier. Esta pestaña convierte una posición del borde en índice con el cero con agua, como haría el programa del microcontrolador."
        : "En el modelo mínimo manda la lectura a ojo de la regla: la temperatura (termómetro de ±1 °C) pesa mucho menos. Para mejorar: regla con divisiones de 0,5 mm o una pantalla más lejana (más mm por unidad de índice), varias lecturas promediadas y siempre el cero con agua a la misma temperatura que la muestra.";

    private void AvisarTextosModelo()
    {
        foreach (var n in new[] { nameof(ConSensor), nameof(EsInstrumento), nameof(HayOptica), nameof(TextoVerTodo), nameof(TextoVerTodoCompleto), nameof(OptTituloPerfil), nameof(OptEjePerfil),
                                  nameof(OptExplicacion), nameof(EtqBordeAgua), nameof(EtqBordeMuestra), nameof(EtqBordePatron), nameof(MedConsejo) })
            OnPropertyChanged(n);
    }
    /// <summary>El térmico solo necesita las piezas cortadas por el plano (también el M3).</summary>
    public bool HayTermico => Diseno == null || Diseno.Piezas.Count > 0;
    [ObservableProperty] private string _infoEscena = "";
    [ObservableProperty] private List<MaterialTermico> _materiales = new();
    // Lista fija (coincide con el catálogo del motor): si cambiase en tiempo de ejecución el ComboBox perdería la selección.
    public List<string> MaterialesPlaca { get; } = new()
        { "aluminio", "aluminio_anodizado", "cobre", "laton", "acero_inox", "acrilico", "PLA", "madera_MDF", "N-BK7", "silice_fundida" };

    private async Task Trabajo(string que, Func<Task> f)
    {
        if (Ocupado) return;
        Ocupado = true;
        Estado = que + "…";
        var reloj = System.Diagnostics.Stopwatch.StartNew();
        try
        {
            await f();
            if (Estado == que + "…") Estado = $"{que}: listo ({reloj.Elapsed.TotalSeconds:0.0} s)";
        }
        catch (Exception e)
        {
            Estado = $"{que}: {e.Message}";
        }
        finally
        {
            Ocupado = false;
        }
    }

    // ---- apariencia ----
    public string[] Temas => Tema.Temas;
    public string[] Acentos { get; } = Tema.Acentos.Select(a => a.nombre).ToArray();
    [ObservableProperty] private string _temaSel;
    [ObservableProperty] private string _acentoSel;

    partial void OnTemaSelChanged(string value)
    {
        Tema.Aplicar(value, AcentoSel);
        Tema.Guardar(value, AcentoSel);
    }

    partial void OnAcentoSelChanged(string value)
    {
        Tema.Aplicar(TemaSel, value);
        Tema.Guardar(TemaSel, value);
    }

    // ---- vistas (plano de la sección o 3D) ----
    public List<string> Vistas { get; } = new() { "Plano (sección)", "Isométrica", "Frontal", "Superior", "Lateral" };
    public List<string> Vistas3D { get; } = new() { "Isométrica", "Frontal", "Superior", "Lateral" };
    [ObservableProperty] private bool _conica = true;
    [ObservableProperty, NotifyPropertyChangedFor(nameof(DisPlano), nameof(Dis3D))] private string _disVista = "Isométrica";
    [ObservableProperty, NotifyPropertyChangedFor(nameof(OptPlano), nameof(Opt3D))] private string _optVista = "Plano (sección)";
    [ObservableProperty, NotifyPropertyChangedFor(nameof(TerPlano), nameof(Ter3D))] private string _terVista = "Plano (sección)";
    [ObservableProperty] private bool _disCorte;
    [ObservableProperty] private bool _optCorte = true;
    [ObservableProperty] private bool _terCorte = true;
    public bool DisPlano => DisVista.StartsWith("Plano");
    public bool Dis3D => !DisPlano;
    public bool OptPlano => OptVista.StartsWith("Plano");
    public bool Opt3D => !OptPlano;
    public bool TerPlano => TerVista.StartsWith("Plano");
    public bool Ter3D => !TerPlano;

    // ---- pestaña Montaje ----
    [ObservableProperty] private GuiaMontaje? _guia;
    [ObservableProperty] private List<PasoMontaje> _pasos = new();
    [ObservableProperty, NotifyPropertyChangedFor(nameof(PiezasPaso), nameof(VistaPaso))] private PasoMontaje? _pasoSel;
    [ObservableProperty] private string _guiaCabecera = "";
    [ObservableProperty] private string _guiaMateriales = "";
    public IReadOnlyList<string> PiezasPaso => PasoSel?.Piezas ?? new List<string>();
    public string VistaPaso => PasoSel?.Vista ?? "Isométrica";

    private void CargarGuia()
    {
        var g = GuiaMontaje.Leer(Path.Combine(Path.GetDirectoryName(RutaDiseno) ?? ".", "montaje.json"));
        Guia = g;
        Pasos = g?.Pasos ?? new List<PasoMontaje>();
        PasoSel = Pasos.FirstOrDefault();
        GuiaCabecera = g == null ? "Este modelo no tiene guía de montaje (montaje.json)." : $"{g.Resumen}\n\nTiempo: {g.Tiempo}.";
        GuiaMateriales = g == null ? "" :
            "Herramientas:\n• " + string.Join("\n• ", g.Herramientas) + "\n\nConsumibles:\n• " + string.Join("\n• ", g.Consumibles) + "\n\n" + g.Plantillas;
        var carpeta = Path.GetDirectoryName(RutaDiseno) ?? ".";
        RutaVideo = Video.Buscar(carpeta);
        AyudaVideo = RutaVideo != null
            ? "Vista explosionada del modelo, pieza a pieza (" + Path.GetFileName(RutaVideo) + ")"
            : $"No hay video de este modelo. Se hace con «python3 docs/video/generar.py {Path.GetFileName(carpeta)}» " +
              "(Blender), que lo deja en ../O_RTMk_videos; también se busca en videos/ del proyecto y en ORTMK_VIDEOS.";
    }

    // ---- video de vista explosionada (botón «Animation» de Montaje) ----
    [ObservableProperty, NotifyPropertyChangedFor(nameof(HayVideo))] private string? _rutaVideo;
    [ObservableProperty] private string _ayudaVideo = "";
    public bool HayVideo => RutaVideo != null;

    // Cada modelo tiene en fabricacion/ un generar_plantillas*.py que escribe plantillas_*.pdf.
    private string CarpetaFabricacion => Path.Combine(Path.GetDirectoryName(RutaDiseno) ?? ".", "fabricacion");
    private string? Buscar(string patron) =>
        Directory.Exists(CarpetaFabricacion) ? Directory.GetFiles(CarpetaFabricacion, patron).OrderBy(x => x, StringComparer.Ordinal).FirstOrDefault() : null;
    private string RutaPlantillas => Buscar("plantillas_*.pdf") ?? Path.Combine(CarpetaFabricacion, "plantillas.pdf");

    [RelayCommand]
    private async Task AbrirPlantillas()
    {
        if (!File.Exists(RutaPlantillas))
            await Trabajo("Generando las plantillas", async () =>
            {
                var script = Buscar("generar_plantillas*.py") ?? throw new InvalidOperationException("este modelo no tiene plantillas");
                var r = await Motor.Ejecutar("python3", new[] { script });
                if (r.Codigo != 0) throw new InvalidOperationException(r.Error);
            });
        try
        {
            var abrir = OperatingSystem.IsWindows() ? "explorer" : OperatingSystem.IsMacOS() ? "open" : "xdg-open";
            System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(abrir, $"\"{RutaPlantillas}\"") { UseShellExecute = false });
            Estado = "Plantillas: " + RutaPlantillas + " (imprimir al 100 %)";
        }
        catch (Exception e)
        {
            Estado = "No se pudo abrir el PDF: " + e.Message;
        }
    }

    [RelayCommand]
    private void PasoSiguiente()
    {
        int i = PasoSel == null ? -1 : Pasos.IndexOf(PasoSel);
        if (i + 1 < Pasos.Count) PasoSel = Pasos[i + 1];
    }

    [RelayCommand]
    private void PasoAnterior()
    {
        int i = PasoSel == null ? 0 : Pasos.IndexOf(PasoSel);
        if (i > 0) PasoSel = Pasos[i - 1];
    }

    // ---- pestaña Diseño CAD ----
    [ObservableProperty] private List<FilaPieza> _filasPiezas = new();
    [ObservableProperty] private List<string> _parametrosCad = new();
    [ObservableProperty] private string _resumenDiseno = "";
    [ObservableProperty] private bool _verTodoDiseno = true;

    public string RutaFcstd
    {
        get
        {
            var dir = Path.GetDirectoryName(RutaDiseno) ?? ".";
            var fuente = Diseno?.FuenteCad;
            var p = Path.Combine(dir, "cad", string.IsNullOrEmpty(fuente) ? "M1_minimo.FCStd" : fuente);
            return p;
        }
    }

    public async Task CargarDiseno(string ruta)
    {
        await Trabajo("Leyendo el diseño", async () =>
        {
            var d = await Task.Run(() => Diseno.Leer(ruta));
            RutaDiseno = ruta;
            ModeloSel = Modelos.FirstOrDefault(m => MismaRuta(m.Ruta, ruta));
            Diseno = d;
            Titulo = "O_RTMk — refractómetro casero (" + (ModeloSel?.Nombre ?? d.Modelo) + ")";
            Optica = null;
            Termico = null;
            // Los resultados son del modelo anterior: se borran (los valores escritos por el usuario se quedan).
            ResumenTermico = "";
            MedResultado = "";
            IncTexto = "";
            FilasIncertidumbre = new();
            ActualizarTablaDiseno();
            CargarGuia();
            CargarExtrasModelo();
            Estado = $"Diseño {d.Modelo} cargado de {Path.GetFileName(ruta)} (CAD: {d.FuenteCad}, {d.Solidos.Count} sólidos)";
        });
        OnPropertyChanged(nameof(EsLaser));
        AvisarTextosModelo();
        OnPropertyChanged(nameof(HayTermico));
        OnPropertyChanged(nameof(HayOptica));
        if (EsInstrumento) OptVerTodo = true;  // el LED y el sensor quedan lejos del prisma
        if (HayOptica) await SimularOptica();
    }

    private void ActualizarTablaDiseno()
    {
        var d = Diseno;
        if (d == null) return;
        var filas = new List<FilaPieza>();
        // Todas las piezas del CAD (también soportes y panel). Masa = ρ·V con el volumen real del sólido.
        // Los componentes de varias piezas (placas, cables) ocupan una sola fila.
        foreach (var g in d.Solidos.GroupBy(x => x.Grupo))
        {
            if (g.Count() > 1 || g.First().Nombre != g.Key)
            {
                var f = g.First();
                var desc = f.Rol == "cable" ? $"{g.Count()} cables; pase el ratón por cada uno en la vista 3D"
                    : (f.Descripcion.Contains(':') ? f.Descripcion[..f.Descripcion.IndexOf(':')] : f.Descripcion) + $" ({g.Count()} piezas)";
                var mats = g.Select(x => x.Material).Where(x => x.Length > 0).Distinct().ToList();
                filas.Add(new FilaPieza(g.Key, f.Rol, mats.Count == 1 ? mats[0] : "varios", "—", "—", "—", "—", "—", "—", new SolidColorBrush(f.Color), desc));
                continue;
            }
            var so = g.First();
            var nombreMat = so.Rol == "muestra" ? "agua" : so.Material;
            var m = Materiales.FirstOrDefault(x => x.Nombre == nombreMat);
            var muestra = new SolidColorBrush(so.Color);
            var mat = so.Rol == "muestra" ? "muestra (agua)" : (so.Material.Length > 0 ? so.Material : "—");
            if (m == null)
            {
                filas.Add(new FilaPieza(so.Nombre, so.Rol, mat, "—", "—", "—", "—", "—", "—", muestra, so.Descripcion));
                continue;
            }
            double masa = m.Rho * so.Volumen * 1e-9, cap = masa * m.C;
            filas.Add(new FilaPieza(so.Nombre, so.Rol, mat, $"{m.K:0.###}", $"{m.Rho:0}", $"{m.C:0}",
                $"{m.K / (m.Rho * m.C) * 1e6:0.###}", $"{masa * 1e3:0.00}", $"{cap:0.00}", muestra, so.Descripcion));
        }
        FilasPiezas = filas;
        ParametrosCad = d.Parametros.Select(p => $"{p.clave} = {p.valor}").ToList();
        if (!d.EsLaser)
        {
            ResumenDiseno = d.HayInstrumento
                ? string.Join("\n", new[]
                {
                    $"Instrumento de luz reflejada (M3): LED ámbar con difusor y filtro interferencial de {d.LongitudOnda:0.0} nm (anchura {d.AnchoBandaNm:0} nm)",
                    $"Prisma de {d.VidrioPrisma} a medida, β = {d.BetaPrisma:0.00}°; lente de f = {d.FocalLente:0.0} mm enfocada a infinito",
                    $"Sensor de línea {d.DetectorModelo}: {d.DetectorPixeles} píxeles de {d.DetectorPaso:0.#} µm ({d.DetectorPixeles * d.DetectorPaso * 1e-3:0.#} mm), rango de diseño n = {d.RangoNMin:0.00}–{d.RangoNMax:0.00}",
                    d.HayControl ? $"Montura termostatada: consigna {d.ControlConsigna:0.#} °C, Peltier ±{d.ControlPmax:0.#} W" : "",
                    d.HayTermometro ? $"Pt100: exactitud ±{d.TermExactitud:0.##} °C, resolución {d.TermResolucion:0.##} °C, τ = {d.TermTau:0} s" : "",
                    "La óptica viene del motor («ortmk geometria»): con ella se construyó el CAD y con ella se simula el sensor (pestaña Sensor).",
                }.Where(t => t.Length > 0))
                : "Instrumento de referencia (M3). Este diseño no trae la óptica del instrumento: vuelva a exportarlo desde el CAD.";
            return;
        }
        ResumenDiseno = string.Join("\n", new[]
        {
            $"Láser: λ = {d.LongitudOnda:0} nm, {d.Potencia:0.#} mW, haz Ø {d.DiametroHaz:0.#} mm, polarización {d.Polarizacion:0}° ({(Math.Abs(d.Polarizacion) < 45 ? "p" : "s")})",
            d.HayVarilla ? $"Varilla: r = {d.VarillaRadio:0.##} mm en ({d.VarillaCentro.X:0.0}, {d.VarillaCentro.Y:0.0}) mm — abre el haz en abanico" : "Sin varilla",
            d.DetectorPixeles > 0
                ? $"Sensor de línea {d.DetectorModelo}: {d.DetectorPixeles} píxeles de {d.DetectorPaso:0.#} µm ({d.PantallaLongitud:0.#} mm)"
                : $"Pantalla con regla: {d.PantallaLongitud:0} mm, divisiones de {d.PantallaResolucion:0.#} mm",
            d.HayControl ? $"Control de temperatura: consigna {d.ControlConsigna:0.#} °C, ±{d.ControlPmax:0.#} W" : "Sin control de temperatura",
            d.HayTermometro ? $"Termómetro: exactitud ±{d.TermExactitud:0.#} °C, resolución {d.TermResolucion:0.##} °C, τ = {d.TermTau:0} s, punta en ({d.PuntaTermometro.X:0.0}, {d.PuntaTermometro.Y:0.0}) mm" : "Sin termómetro",
        });
    }

    /// <summary>Resultado de la óptica del M3: borde en píxeles del sensor, rango y nitidez.</summary>
    private void MostrarOpticaInstrumento(ResultadoOptico r)
    {
        var px = Enumerable.Range(0, r.I.Length).Select(i => (double)i).ToArray();
        double imax = r.I.Length > 0 ? Math.Max(1e-12, r.I.Max()) : 1;
        Perfil = new List<Serie>
        {
            new("irradiancia en el sensor (relativa)", Color.FromRgb(200, 20, 20), px, r.I.Select(v => v / imax).ToArray()),
            new("cociente muestra / prisma seco", Color.FromRgb(120, 160, 230), px, r.Cociente),
        };
        BordeCursor = r.BordePx;
        bool dentro = !double.IsNaN(r.BordePx);
        OptTexto = string.Join("\n", new[]
        {
            $"n prisma (λ = {r.LongitudOnda:0.0} nm, Tp) = {r.NPrisma:0.000000}     n muestra = {r.NMuestra:0.000000}",
            double.IsNaN(r.ThetaC) ? "sin ángulo crítico: la muestra tiene más índice que el prisma" : $"ángulo crítico θc = {r.ThetaC:0.000}°   (el sensor recoge {r.ThetaMin:0.00}–{r.ThetaMax:0.00}°)",
            $"rango que cubre el sensor: n = {r.NMin:0.0000} … {r.NMax:0.0000}",
            dentro ? $"borde claro/oscuro: píxel {r.BordePx:0.0} de {r.Pixeles} ({r.Borde:0.00} mm a lo largo del sensor)" : "borde fuera del sensor",
            dentro ? $"sensibilidad: {r.DnPorPx:0.00e0} de índice por píxel → 1 píxel ≈ {r.DnPorPx / 1.4e-3:0.000} °Bx" : "",
            dentro && !double.IsNaN(r.AnchoBorde) ? $"nitidez: transición 10–90 % de {r.AnchoBorde / Math.Max(1e-9, r.PasoUm * 1e-3):0} píxeles ({r.AnchoBorde:0.00} mm); desenfoque de la lente σ = {r.Desenfoque / Math.Max(1e-9, r.PasoUm * 1e-3):0.#} px" : "",
            $"luz que pasa a la muestra (en el rango del sensor): {100 * r.FraccionMuestra:0.0} %",
            $"zona iluminada de la cara de medida: x = {r.ZonaX0:0.0} … {r.ZonaX1:0.0} mm",
            "",
            "El ruido del sensor y la búsqueda del borde se simulan en la pestaña Sensor.",
        }.Where(t => t.Length > 0 || true));
    }

    [RelayCommand]
    private async Task RecargarDiseno()
    {
        if (File.Exists(RutaDiseno)) await CargarDiseno(RutaDiseno);
    }

    [RelayCommand]
    private async Task ExportarDesdeCad()
    {
        var fcstd = RutaFcstd;
        string linea = "";
        await Trabajo("Exportando desde FreeCAD", async () => { linea = await Motor.ExportarDesdeFreeCad(fcstd, RutaDiseno); });
        if (linea.Length > 0)
        {
            await CargarDiseno(RutaDiseno);
            Estado = linea;
        }
    }

    [RelayCommand]
    private void AbrirEnFreeCad()
    {
        try
        {
            System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(Environment.GetEnvironmentVariable("FREECAD") ?? "freecad", $"\"{RutaFcstd}\"")
                { UseShellExecute = false });
            Estado = "FreeCAD abierto: tras modificar y guardar, pulse «Exportar desde el CAD».";
        }
        catch (Exception e)
        {
            Estado = "No se pudo abrir FreeCAD: " + e.Message;
        }
    }

    // ---- pestaña Óptica ----
    [ObservableProperty] private string _optMuestra = "sacarosa:20";
    [ObservableProperty] private string _optT = "22";
    [ObservableProperty] private string _optTp = "";
    [ObservableProperty] private string _optRayos = "241";
    [ObservableProperty] private bool _optVerTodo = true;
    [ObservableProperty] private ResultadoOptico? _optica;
    [ObservableProperty] private string _optTexto = "";
    [ObservableProperty] private IReadOnlyList<Serie>? _perfil;
    [ObservableProperty] private double _bordeCursor = double.NaN;

    [RelayCommand]
    private async Task SimularOptica()
    {
        if (Diseno == null) return;
        await Trabajo("Trazando rayos", async () =>
        {
            var args = new List<string> { "optica", "--diseno", RutaDiseno, "--muestra", OptMuestra.Trim(), "--T", F(Num(OptT, 20)), "--dibujar", F(Math.Clamp(Num(OptRayos, 241), 3, 1000)) };
            if (!string.IsNullOrWhiteSpace(OptTp)) args.AddRange(new[] { "--Tp", F(Num(OptTp, 20)) });
            var r = ResultadoOptico.Desde(await Motor.Json(args.ToArray()));
            Optica = r;
            if (r.Instrumento)
            {
                MostrarOpticaInstrumento(r);
                return;
            }
            bool sen = ConSensor;
            Perfil = new List<Serie> { new(sen ? "intensidad en el sensor" : "intensidad en la pantalla", Color.FromRgb(200, 20, 20), r.S, r.I) };
            BordeCursor = r.Borde;
            double paso = Diseno.DetectorPaso > 0 ? Diseno.DetectorPaso * 1e-3 : 0.008;
            string borde = double.IsNaN(r.Borde) ? (sen ? "fuera del sensor" : "fuera de la pantalla")
                : sen ? $"{r.Borde:0.00} mm a lo largo del sensor (píxel {r.Borde / paso:0})" : $"{r.Borde:0.00} mm en la regla";
            OptTexto = string.Join("\n", new[]
            {
                $"n prisma (λ, Tp) = {r.NPrisma:0.000000}     n muestra = {r.NMuestra:0.000000}",
                $"ángulo crítico θc = {r.ThetaC:0.000}°   (el abanico cubre {r.ThetaMin:0.00}–{r.ThetaMax:0.00}°)",
                $"rango medible: n = {r.NMin:0.0000} … {r.NMax:0.0000}",
                $"borde claro/oscuro: {borde}",
                double.IsNaN(r.Borde) ? "" : sen
                    ? $"sensibilidad: {r.DnDs:0.00e0} por mm = {r.DnDs * paso:0.00e0} por píxel  → 1 píxel ≈ {r.DnDs * paso / 1.4e-4 * 0.1:0.000} °Bx"
                    : $"sensibilidad: {r.DnDs:0.00e0} por mm  → 1 mm de regla ≈ {r.DnDs / 1.4e-4 * 0.1:0.0} °Bx",
                double.IsNaN(r.Borde) ? "" : $"nitidez: σ = {r.Desenfoque:0.00} mm (transición 10–90 % {r.AnchoBorde:0.0} mm)",
                $"luz que entra en la muestra: {100 * r.FraccionMuestra:0.0} % (se calienta si la absorbe)",
                $"zona iluminada de la cara de medida: x = {r.ZonaX0:0.0} … {r.ZonaX1:0.0} mm",
            }.Where(s => s.Length > 0));
        });
    }

    // ---- pestaña Térmico ----
    [ObservableProperty] private string _terMuestra = "sacarosa:12";
    [ObservableProperty] private string _terTAmb = "22";
    [ObservableProperty] private string _terTMuestra = "8";
    [ObservableProperty] private string _terHR = "50";
    [ObservableProperty] private string _terH = "8";
    [ObservableProperty] private string _terDuracion = "600";
    [ObservableProperty] private string _terPaso = "0.5";
    [ObservableProperty] private string _terMalla = "0.4";
    [ObservableProperty] private string _terPlaca = "aluminio";
    [ObservableProperty] private bool _terPasta;
    [ObservableProperty] private bool _terTapa;
    [ObservableProperty] private bool _terEvaporacion = true;
    [ObservableProperty] private bool _terTermEnMuestra;
    [ObservableProperty] private string _terAbsorcion = "0";
    [ObservableProperty] private bool _terCalentar;
    [ObservableProperty] private string _terPotencia = "0.5";
    [ObservableProperty] private string _terMano = "0";
    [ObservableProperty] private ResultadoTermico? _termico;
    [ObservableProperty] private int _instantanea;
    [ObservableProperty] private int _instantaneaMax;
    [ObservableProperty] private string _tiempoTexto = "";
    [ObservableProperty] private int _campoIndice;
    [ObservableProperty] private Campo _campo;
    [ObservableProperty] private string _capaSel = "todas";
    [ObservableProperty] private string _capa = "";
    [ObservableProperty] private bool _reproduciendo;
    [ObservableProperty] private IReadOnlyList<Serie>? _seriesTemperatura, _seriesFlujos, _seriesEnergia, _seriesBrix;
    [ObservableProperty] private double _cursorT = double.NaN;
    [ObservableProperty] private List<FilaTermica> _filasTermicas = new();
    [ObservableProperty] private List<FilaFlujo> _filasFlujos = new();
    [ObservableProperty] private string _resumenTermico = "";
    [ObservableProperty] private string _textoInstante = "";

    public List<string> Capas { get; } = new() { "todas", "prisma", "muestra", "base", "termometro" };
    public List<string> Campos { get; } = new() { "Temperatura (°C)", "Cambio desde el inicio (K)", "Densidad de flujo de calor |q| (W/m²)" };

    private readonly DispatcherTimer _reloj;

    partial void OnCampoIndiceChanged(int value) => Campo = (Campo)value;
    partial void OnCapaSelChanged(string value) => Capa = value == "todas" ? "" : value;
    partial void OnInstantaneaChanged(int value) => ActualizarInstante();

    partial void OnReproduciendoChanged(bool value)
    {
        if (value) _reloj.Start();
        else _reloj.Stop();
    }

    [RelayCommand]
    private async Task SimularTermico()
    {
        if (Diseno == null) return;
        Reproduciendo = false;
        await Trabajo("Simulando la transferencia de calor", async () =>
        {
            var e = new JsonObject
            {
                ["muestra"] = TerMuestra.Trim(),
                ["T_ambiente_C"] = Num(TerTAmb, 22),
                ["T_muestra_C"] = Num(TerTMuestra, Num(TerTAmb, 22)),
                ["humedad_relativa"] = Math.Clamp(Num(TerHR, 50) / 100, 0, 1),
                ["h_conveccion_W_m2K"] = Num(TerH, 8),
                ["duracion_s"] = Num(TerDuracion, 600),
                ["paso_s"] = Num(TerPaso, 0.5),
                ["malla_mm"] = Num(TerMalla, 0.4),
                ["instantaneas"] = 81,
                ["tapa"] = TerTapa,
                ["evaporacion"] = TerEvaporacion,
                ["absorcion_laser_muestra"] = Math.Clamp(Num(TerAbsorcion, 0), 0, 1),
                ["termometro_en"] = TerTermEnMuestra ? "muestra" : "cad",
                ["materiales"] = new JsonObject { ["base"] = string.IsNullOrEmpty(TerPlaca) ? "aluminio" : TerPlaca },
            };
            if (TerPasta)
                e["resistencias_contacto_m2K_W"] = new JsonObject { ["base|prisma"] = 1e-5, ["base|termometro"] = 1e-5 };
            var fuentes = new JsonArray();
            if (TerCalentar)
                fuentes.Add(new JsonObject { ["tipo"] = "potencia", ["rol"] = "base", ["valor"] = Num(TerPotencia, 0.5), ["etiqueta"] = "resistencia en la placa" });
            double mano = Num(TerMano, 0);
            if (mano > 0)  // dedos sujetando el prisma: flujo por las caras inclinadas durante «mano» segundos
                fuentes.Add(new JsonObject { ["tipo"] = "temperatura", ["rol"] = "prisma", ["region"] = new JsonArray(-20, -30, 20, -14), ["valor"] = 34.0, ["hasta_s"] = mano, ["etiqueta"] = "dedos (34 °C)" });
            e["fuentes"] = fuentes;
            AplicarEscenarioModelo(e, fuentes);
            var tmp = Path.Combine(Path.GetTempPath(), $"ortmk_escenario_{Environment.ProcessId}.json");
            await File.WriteAllTextAsync(tmp, e.ToJsonString());
            var (json, _) = await Motor.JsonArchivo("termico", "--diseno", RutaDiseno, "--escenario", tmp);
            var r = await Task.Run(() => ResultadoTermico.Desde(json));
            Termico = r;
            InstantaneaMax = Math.Max(0, r.Instantaneas.Count - 1);
            ConstruirGraficasTermicas(r);
            Instantanea = InstantaneaMax;
            ActualizarInstante();
        });
    }

    private static readonly Color[] Colores =
    {
        Color.FromRgb(31, 119, 180), Color.FromRgb(214, 39, 40), Color.FromRgb(44, 160, 44), Color.FromRgb(255, 127, 14),
        Color.FromRgb(148, 103, 189), Color.FromRgb(140, 86, 75), Color.FromRgb(227, 119, 194), Color.FromRgb(23, 190, 207),
    };

    private static Color ColorRol(string rol) => rol switch
    {
        "prisma" => Color.FromRgb(31, 119, 180),
        "muestra" => Color.FromRgb(44, 160, 44),
        "base" => Color.FromRgb(127, 127, 127),
        "termometro" => Color.FromRgb(148, 103, 189),
        _ => Color.FromRgb(140, 86, 75),
    };

    private void ConstruirGraficasTermicas(ResultadoTermico r)
    {
        var t = r.T;
        var temp = new List<Serie>
        {
            new("cara de medida (zona iluminada)", Color.FromRgb(214, 39, 40), t, r.TContacto),
            new("lectura del termómetro", Color.FromRgb(138, 143, 152), t, r.TLectura, true),
        };
        foreach (var p in r.Piezas) temp.Add(new Serie($"media {p.Rol}", ColorRol(p.Rol), t, p.TMedia));
        SeriesTemperatura = temp;

        var flujos = new List<Serie>();
        int k = 0;
        foreach (var f in r.Flujos) flujos.Add(new Serie($"{f.De} → {f.A}", Colores[k++ % Colores.Length], t, f.W.Select(w => w * 1e3).ToArray()));
        var perdidas = new double[t.Length];
        for (int i = 0; i < t.Length; ++i)
            perdidas[i] = r.Piezas.Sum(p => p.Conveccion[i] + p.Radiacion[i] + p.Evaporacion[i]) * 1e3;
        flujos.Add(new Serie("pérdidas al ambiente (todas)", Color.FromRgb(138, 143, 152), t, perdidas, true));
        SeriesFlujos = flujos;

        var energia = new List<Serie>();
        foreach (var p in r.Piezas) energia.Add(new Serie($"almacenada {p.Rol}", ColorRol(p.Rol), t, p.Almacenada));
        var evap = r.Integrar(r.Piezas.Select(p => p.Evaporacion).Aggregate(new double[t.Length], (a, b) => a.Zip(b, (x, y) => x + y).ToArray()));
        if (evap.Length > 0 && evap[^1] > 1e-6) energia.Add(new Serie("perdida por evaporación", Color.FromRgb(23, 190, 207), t, evap.Select(x => -x).ToArray(), true));
        SeriesEnergia = energia;

        var err = r.BrixEst.Select(b => b - r.BrixReal).ToArray();
        SeriesBrix = new List<Serie>
        {
            new("error °Brix (ATC con el termómetro)", Color.FromRgb(214, 39, 40), t, err),
            new("+0,1 °Bx", Color.FromRgb(150, 150, 150), new[] { t[0], t[^1] }, new[] { 0.1, 0.1 }, true),
            new("−0,1 °Bx", Color.FromRgb(150, 150, 150), new[] { t[0], t[^1] }, new[] { -0.1, -0.1 }, true),
        };
        int L = t.Length - 1;
        string espera = r.TBrixOk < 0 ? "no se alcanza en la simulación" : $"desde t = {r.TBrixOk:0} s";
        ResumenTermico = string.Join("\n", new[]
        {
            $"{r.Muestra}: °Brix real {r.BrixReal:0.00}, nD20 real {r.ND20Real:0.00000}",
            $"Error < 0,1 °Bx {espera}.  Al final: cara {r.TContacto[L]:0.00} °C, termómetro {r.TLectura[L]:0.0} °C → {r.BrixEst[L]:0.00} °Bx",
            $"Láser absorbido disponible: {r.LaserW * 1e3:0.00} mW llegan a la muestra.   Balance de energía: {r.Balance[L]:0.0e0} J (debe ser ≈ 0)",
        }.Concat(r.ResumenElectrico));
    }

    private void ActualizarInstante()
    {
        var r = Termico;
        if (r == null || r.TInstantanea.Length == 0)
        {
            TextoInstante = "";
            return;
        }
        int s = Math.Clamp(Instantanea, 0, r.TInstantanea.Length - 1);
        double tt = r.TInstantanea[s];
        CursorT = tt;
        int k = r.IndiceSerie(tt);
        TiempoTexto = $"t = {tt:0} s";
        TextoInstante = $"t = {tt:0} s   cara de medida {r.TContacto[k]:0.00} °C   termómetro {r.TLectura[k]:0.0} °C   °Brix estimado {r.BrixEst[k]:0.00} (real {r.BrixReal:0.00})";
        var filas = new List<FilaTermica>();
        foreach (var p in r.Piezas)
        {
            var perd = r.Integrar(p.Conveccion.Zip(p.Radiacion, (a, b) => a + b).Zip(p.Evaporacion, (a, b) => a + b).ToArray());
            // Tiempo característico de difusión a través de la pieza: L²/α con L = raíz del área de la sección.
            double tauDif = p.Area * 1e-6 / (p.Difusividad * 1e-6);
            filas.Add(new FilaTermica($"{p.Rol}", p.Material, $"{p.Masa:0.00} g", $"{p.CapacidadCalorifica:0.000} J/K", $"{p.T0:0.0}",
                $"{p.TMedia[k]:0.00}", $"{p.Almacenada[k]:+0.00;-0.00} J", $"{perd[k]:+0.00;-0.00} J", $"{tauDif:0} s"));
        }
        FilasTermicas = filas;
        FilasFlujos = r.Flujos.Select(f =>
        {
            var acc = r.Integrar(f.W);
            return new FilaFlujo($"{f.De} → {f.A}", $"{f.W[k] * 1e3:+0.00;-0.00} mW", $"{acc[k]:+0.00;-0.00} J");
        }).ToList();
    }

    // ---- pestaña Medida ----
    [ObservableProperty] private string _medPosicion = "";
    [ObservableProperty] private string _medT = "22";
    [ObservableProperty] private string _medAgua = "";
    [ObservableProperty] private string _medTAgua = "22";
    [ObservableProperty] private string _medPatron = "";
    [ObservableProperty] private string _medPosPatron = "";
    [ObservableProperty] private string _medTPatron = "22";
    [ObservableProperty] private string _medResultado = "";
    [ObservableProperty] private string _incMuestra = "sacarosa:20";
    [ObservableProperty] private string _incT = "22";
    [ObservableProperty] private string _incGradiente = "0.5";
    [ObservableProperty] private List<FilaIncertidumbre> _filasIncertidumbre = new();
    [ObservableProperty] private string _incTexto = "";

    [RelayCommand]
    private async Task SimularLecturas()
    {
        if (Diseno == null) return;
        await Trabajo("Simulando lo que se leería en la regla", async () =>
        {
            var a = ResultadoOptico.Desde(await Motor.Json("optica", "--diseno", RutaDiseno, "--muestra", "agua", "--T", F(Num(MedTAgua, 22)), "--dibujar", "3"));
            var m = ResultadoOptico.Desde(await Motor.Json("optica", "--diseno", RutaDiseno, "--muestra", IncMuestra.Trim(), "--T", F(Num(MedT, 22)), "--dibujar", "3"));
            double res = Diseno.PantallaResolucion > 0 ? Diseno.PantallaResolucion / 2 : 0.5;  // se lee a media división
            double Redondeo(double s) => Math.Round(s / res) * res;
            MedAgua = Redondeo(a.Borde).ToString("0.0", Inv);
            MedPosicion = Redondeo(m.Borde).ToString("0.0", Inv);
        });
        await CalcularRegla();
    }

    [RelayCommand]
    private async Task CalcularRegla()
    {
        if (Diseno == null || string.IsNullOrWhiteSpace(MedPosicion)) return;
        await Trabajo("Convirtiendo la lectura", async () =>
        {
            var args = new List<string> { "regla", "--diseno", RutaDiseno, "--posicion", F(Num(MedPosicion, 0)), "--T", F(Num(MedT, 20)) };
            if (!string.IsNullOrWhiteSpace(MedAgua)) args.AddRange(new[] { "--agua", F(Num(MedAgua, 0)), "--T-agua", F(Num(MedTAgua, 20)) });
            if (!string.IsNullOrWhiteSpace(MedPatron) && !string.IsNullOrWhiteSpace(MedPosPatron))
                args.AddRange(new[] { "--patron", MedPatron.Trim(), "--posicion-patron", F(Num(MedPosPatron, 0)), "--T-patron", F(Num(MedTPatron, 20)) });
            var j = await Motor.Json(args.ToArray());
            double brix = J.Num(j["brix"]);
            MedResultado = string.Join("\n", new[]
            {
                $"n (λ del láser, {Num(MedT, 20):0.0} °C) = {J.Num(j["n_lambda_T"]):0.00000}",
                $"nD ({Num(MedT, 20):0.0} °C) = {J.Num(j["nD_T"]):0.00000}",
                $"nD20 (con ATC) = {J.Num(j["nD20"]):0.00000}",
                double.IsNaN(brix) ? "°Brix: fuera de la tabla" : $"°Brix = {brix:0.0}",
                string.IsNullOrWhiteSpace(MedAgua) ? "(sin cero con agua: se confía en la posición del CAD)" :
                    $"corrección de la regla: {J.Num(j["desfase_mm"]):+0.00;-0.00} mm, escala {J.Num(j["escala"]):0.0000}",
            });
        });
        await CalcularIncertidumbre();
    }

    [RelayCommand]
    private async Task CalcularIncertidumbre()
    {
        if (Diseno == null) return;
        await Trabajo("Presupuesto de incertidumbre", async () =>
        {
            var j = await Motor.Json("incertidumbre", "--diseno", RutaDiseno, "--muestra", IncMuestra.Trim(), "--T", F(Num(IncT, 22)),
                "--gradiente", F(Num(IncGradiente, 0.5)));
            var items = j["contribuciones"]!.AsArray().Select(x => (f: J.Str(x!["fuente"]), u: J.Num(x["u_n"]), n: J.Str(x["nota"]))).ToList();
            double max = Math.Max(1e-12, items.Max(i => i.u));
            FilasIncertidumbre = items.OrderByDescending(i => i.u)
                .Select(i => new FilaIncertidumbre(i.f, i.u.ToString("0.0e0"), 260 * i.u / max, i.n)).ToList();
            IncTexto = $"u(n) = {J.Num(j["u_n"]):0.0e0}   U(k=2) = {J.Num(j["U_n_k2"]):0.0e0}   →   u = {J.Num(j["u_brix"]):0.00} °Bx,  U(k=2) = {J.Num(j["U_brix_k2"]):0.00} °Bx";
        });
    }
}

/// <summary>Un modelo del proyecto con diseño exportado (modelos/*/diseno.json).</summary>
public sealed record ModeloDisponible(string Nombre, string Ruta)
{
    public override string ToString() => Nombre;
}
