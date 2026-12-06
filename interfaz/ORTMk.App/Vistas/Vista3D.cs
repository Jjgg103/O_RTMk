using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Media;
using Avalonia.Threading;
using ORTMk.Modelos;

namespace ORTMk.Vistas;

/// <summary>
/// Visor 3D del diseño exportado del CAD (mallas de FreeCAD). Dibuja en la tarjeta gráfica (OpenGL, con búfer de
/// profundidad y antialiasing: <see cref="LienzoGL"/>); si no hay OpenGL, vuelve al algoritmo del pintor
/// (<c>Vista3D.Pintor.cs</c>). Puede cortar el conjunto por el plano del láser (y = 0) y colocar en ese plano el mapa
/// térmico o el abanico láser calculados por el motor. Arrastrar: girar · botón derecho o Mayús: desplazar ·
/// rueda: zoom · doble clic: vista inicial.
/// </summary>
public sealed partial class Vista3D : Panel
{
    public static readonly StyledProperty<Diseno?> DisenoProperty = AvaloniaProperty.Register<Vista3D, Diseno?>(nameof(Diseno));
    public static readonly StyledProperty<ResultadoOptico?> OpticaProperty = AvaloniaProperty.Register<Vista3D, ResultadoOptico?>(nameof(Optica));
    public static readonly StyledProperty<ResultadoTermico?> TermicoProperty = AvaloniaProperty.Register<Vista3D, ResultadoTermico?>(nameof(Termico));
    public static readonly StyledProperty<int> InstantaneaProperty = AvaloniaProperty.Register<Vista3D, int>(nameof(Instantanea));
    public static readonly StyledProperty<Campo> CampoProperty = AvaloniaProperty.Register<Vista3D, Campo>(nameof(Campo));
    public static readonly StyledProperty<string> CapaProperty = AvaloniaProperty.Register<Vista3D, string>(nameof(Capa), "");
    public static readonly StyledProperty<string> PresetProperty = AvaloniaProperty.Register<Vista3D, string>(nameof(Preset), "Isométrica");
    public static readonly StyledProperty<bool> ConicaProperty = AvaloniaProperty.Register<Vista3D, bool>(nameof(Conica), true);
    public static readonly StyledProperty<bool> CorteProperty = AvaloniaProperty.Register<Vista3D, bool>(nameof(Corte));
    public static readonly StyledProperty<bool> EtiquetasProperty = AvaloniaProperty.Register<Vista3D, bool>(nameof(Etiquetas));
    public static readonly StyledProperty<IReadOnlyList<string>?> ResaltarProperty = AvaloniaProperty.Register<Vista3D, IReadOnlyList<string>?>(nameof(Resaltar));
    public static readonly StyledProperty<string> InfoProperty =
        AvaloniaProperty.Register<Vista3D, string>(nameof(Info), "", defaultBindingMode: Avalonia.Data.BindingMode.OneWayToSource);

    public Diseno? Diseno { get => GetValue(DisenoProperty); set => SetValue(DisenoProperty, value); }
    public ResultadoOptico? Optica { get => GetValue(OpticaProperty); set => SetValue(OpticaProperty, value); }
    public ResultadoTermico? Termico { get => GetValue(TermicoProperty); set => SetValue(TermicoProperty, value); }
    public int Instantanea { get => GetValue(InstantaneaProperty); set => SetValue(InstantaneaProperty, value); }
    public Campo Campo { get => GetValue(CampoProperty); set => SetValue(CampoProperty, value); }
    public string Capa { get => GetValue(CapaProperty); set => SetValue(CapaProperty, value); }
    /// <summary>Isométrica, Frontal, Superior o Lateral.</summary>
    public string Preset { get => GetValue(PresetProperty); set => SetValue(PresetProperty, value); }
    /// <summary>Proyección cónica (perspectiva real) u ortográfica.</summary>
    public bool Conica { get => GetValue(ConicaProperty); set => SetValue(ConicaProperty, value); }
    /// <summary>Quita la mitad delantera (y &gt; 0) para ver el plano del láser.</summary>
    public bool Corte { get => GetValue(CorteProperty); set => SetValue(CorteProperty, value); }
    public bool Etiquetas { get => GetValue(EtiquetasProperty); set => SetValue(EtiquetasProperty, value); }
    /// <summary>Nombres (o papeles) de las piezas a resaltar; el resto se atenúa.</summary>
    public IReadOnlyList<string>? Resaltar { get => GetValue(ResaltarProperty); set => SetValue(ResaltarProperty, value); }
    public string Info { get => GetValue(InfoProperty); set => SetValue(InfoProperty, value); }

    /// <summary>ORTMK_3D=pintor obliga a dibujar sin OpenGL (para comparar o si la tarjeta da problemas).</summary>
    private static readonly bool ForzarPintor =
        string.Equals(Environment.GetEnvironmentVariable("ORTMK_3D"), "pintor", StringComparison.OrdinalIgnoreCase);

    private readonly LienzoGL? _gl;
    private readonly Superposicion _sup;
    private Pintado? _pintado;
    /// <summary>true si se dibuja con el algoritmo del pintor (no hay OpenGL o se ha pedido así).</summary>
    private bool _pintor;

    static Vista3D()
    {
        AffectsRender<Vista3D>(DisenoProperty, OpticaProperty, TermicoProperty, InstantaneaProperty, CampoProperty, CapaProperty,
            PresetProperty, ConicaProperty, CorteProperty, ResaltarProperty, EtiquetasProperty);
    }

    public Vista3D()
    {
        ClipToBounds = true;
        Background = Brushes.Transparent;  // recibe el puntero en toda el área
        RenderOptions.SetBitmapInterpolationMode(this, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        _pintor = ForzarPintor;
        if (_pintor)
        {
            _pintado = new Pintado(this) { IsHitTestVisible = false };
            Children.Add(_pintado);
        }
        else
        {
            _gl = new LienzoGL(this) { IsHitTestVisible = false };
            Children.Add(_gl);
        }
        _sup = new Superposicion(this) { IsHitTestVisible = false };
        Children.Add(_sup);
        ActualThemeVariantChanged += (_, _) => Refrescar();
        AplicarPreset();
    }

    protected override void OnAttachedToVisualTree(VisualTreeAttachmentEventArgs e)
    {
        base.OnAttachedToVisualTree(e);
        ComprobarGL();
    }

    /// <summary>
    /// Si, ya visible, la tarjeta no ha llegado a inicializarse en un segundo (sin OpenGL, o Avalonia dibujando por
    /// software), se dibuja con el pintor.
    /// </summary>
    private void ComprobarGL()
    {
        if (_gl == null || _pintor || _gl.Inicializado) return;
        DispatcherTimer.RunOnce(() =>
        {
            if (_pintor || _gl.Inicializado || VisualRoot == null) return;
            if (!IsEffectivelyVisible || Bounds.Width < 1) return;  // se vuelve a mirar cuando se muestre
            UsarPintor(_gl.Error.Length > 0 ? _gl.Error : "OpenGL no disponible");
        }, TimeSpan.FromSeconds(1.0));
    }

    /// <summary>La tarjeta no está disponible: se quita el lienzo OpenGL y se dibuja con el pintor.</summary>
    internal void UsarPintor(string motivo)
    {
        if (_pintor) return;
        _pintor = true;
        System.Diagnostics.Trace.WriteLine($"Vista3D: sin OpenGL ({motivo}); se usa el algoritmo del pintor");
        if (_gl != null) Children.Remove(_gl);
        _pintado = new Pintado(this) { IsHitTestVisible = false };
        Children.Insert(0, _pintado);
        Refrescar();
    }

    /// <summary>Vuelve a dibujar: en la tarjeta (lienzo y superposición) o con el pintor.</summary>
    private void Refrescar()
    {
        if (Traza) _tFotos.Pedidos++;
        if (_pintor) _pintado?.InvalidateVisual();
        else _gl?.Pedir();
        _sup.InvalidateVisual();
    }

    protected override void OnPropertyChanged(AvaloniaPropertyChangedEventArgs change)
    {
        base.OnPropertyChanged(change);
        if (change.Property == DisenoProperty) PrepararMalla();
        if (change.Property == DisenoProperty || change.Property == CorteProperty) _caras = null;  // caras del pintor
        if (change.Property == OpticaProperty) ++VersionAbanico;
        if (change.Property == PresetProperty || change.Property == DisenoProperty) AplicarPreset();
        if (change.Property == ResaltarProperty || change.Property == DisenoProperty || change.Property == TermicoProperty) Encuadrar();
        if (change.Property == DisenoProperty || change.Property == OpticaProperty || change.Property == TermicoProperty ||
            change.Property == InstantaneaProperty || change.Property == CampoProperty || change.Property == CapaProperty ||
            change.Property == ConicaProperty || change.Property == CorteProperty || change.Property == ResaltarProperty ||
            change.Property == EtiquetasProperty || change.Property == BoundsProperty || change.Property == IsVisibleProperty)
            Refrescar();
        if (change.Property == BoundsProperty || change.Property == IsVisibleProperty) ComprobarGL();
    }

    internal const double CorteY = 0.0;

    // ---- medida de la fluidez (ORTMK_TRAZA): fotogramas dibujados por segundo y tiempo de dibujo ----
    internal static readonly bool Traza = Environment.GetEnvironmentVariable("ORTMK_TRAZA") is { Length: > 0 };
    private sealed class Fotos { public int Pedidos, Dibujados; public double Ms; public long T0 = Environment.TickCount64; }
    private readonly Fotos _tFotos = new();

    /// <summary>Anota un fotograma dibujado y, cada 2 s, escribe la cadencia en la traza.</summary>
    internal void AnotarFotograma(double ms)
    {
        if (!Traza) return;
        _tFotos.Dibujados++;
        _tFotos.Ms += ms;
        long t = Environment.TickCount64;
        if (t - _tFotos.T0 < 2000) return;
        double s = (t - _tFotos.T0) / 1000.0;
        System.Diagnostics.Trace.WriteLine($"Vista3D[{(_pintor ? "pintor" : "OpenGL")}, {Diseno?.Modelo}]: {_tFotos.Dibujados / s:0.0} fps, " +
            $"{_tFotos.Ms / Math.Max(1, _tFotos.Dibujados):0.0} ms por fotograma, {_tFotos.Pedidos} peticiones");
        _tFotos.Dibujados = _tFotos.Pedidos = 0;
        _tFotos.Ms = 0;
        _tFotos.T0 = t;
    }

    // ---- geometría preparada (para la tarjeta, la selección y el pintor) ----
    /// <summary>Malla de la tarjeta: por vértice x, y, z, nx, ny, nz (normal de la cara: sombreado plano).</summary>
    internal float[] MallaVertices { get; private set; } = Array.Empty<float>();
    /// <summary>Por sólido: primer vértice y número de vértices en <see cref="MallaVertices"/>.</summary>
    internal (int inicio, int cuenta)[] MallaRangos { get; private set; } = Array.Empty<(int, int)>();
    /// <summary>Aristas: por vértice x, y, z; por sólido, primer vértice y número de vértices (pares).</summary>
    internal float[] AristasVertices { get; private set; } = Array.Empty<float>();
    internal (int inicio, int cuenta)[] AristasRangos { get; private set; } = Array.Empty<(int, int)>();
    internal int VersionMalla { get; private set; }
    internal int VersionAbanico { get; private set; }

    // Triángulos sin subdividir para identificar la pieza bajo el puntero.
    private V3[] _triP = Array.Empty<V3>();
    private int[] _triSolido = Array.Empty<int>();

    private V3 _centro;
    private double _radio = 100;
    private V3 _centroTodo;
    private double _radioTodo = 100;
    internal readonly GeneradorMapa Mapa = new();

    private void PrepararMalla()
    {
        ++VersionMalla;
        var d = Diseno;
        if (d == null || d.Solidos.Count == 0)
        {
            MallaVertices = AristasVertices = Array.Empty<float>();
            MallaRangos = AristasRangos = Array.Empty<(int, int)>();
            _triP = Array.Empty<V3>();
            _triSolido = Array.Empty<int>();
            return;
        }
        int nTri = d.Solidos.Sum(s => s.Triangulos.Length / 3);
        int nSeg = d.Solidos.Sum(s => s.Aristas.Sum(a => Math.Max(0, a.Length - 1)));
        var mv = new float[nTri * 18];
        var av = new float[nSeg * 6];
        var mr = new (int, int)[d.Solidos.Count];
        var ar = new (int, int)[d.Solidos.Count];
        _triP = new V3[nTri * 3];
        _triSolido = new int[nTri];
        int im = 0, ia = 0, it = 0;
        V3 mn = new(1e300, 1e300, 1e300), mx = new(-1e300, -1e300, -1e300);
        for (int si = 0; si < d.Solidos.Count; ++si)
        {
            var s = d.Solidos[si];
            if (s.Rol != "panel")
            {
                mn = new V3(Math.Min(mn.X, s.Min.X), Math.Min(mn.Y, s.Min.Y), Math.Min(mn.Z, s.Min.Z));
                mx = new V3(Math.Max(mx.X, s.Max.X), Math.Max(mx.Y, s.Max.Y), Math.Max(mx.Z, s.Max.Z));
            }
            int v0 = im / 6;
            for (int k = 0; k + 2 < s.Triangulos.Length; k += 3)
            {
                V3 a = s.Vertices[s.Triangulos[k]], b = s.Vertices[s.Triangulos[k + 1]], c = s.Vertices[s.Triangulos[k + 2]];
                var n = (b - a).Cross(c - a).Unit();
                foreach (var p in new[] { a, b, c })
                {
                    mv[im++] = (float)p.X; mv[im++] = (float)p.Y; mv[im++] = (float)p.Z;
                    mv[im++] = (float)n.X; mv[im++] = (float)n.Y; mv[im++] = (float)n.Z;
                }
                _triP[3 * it] = a; _triP[3 * it + 1] = b; _triP[3 * it + 2] = c;
                _triSolido[it++] = si;
            }
            mr[si] = (v0, im / 6 - v0);
            int a0 = ia / 3;
            foreach (var arista in s.Aristas)
                for (int k = 0; k + 1 < arista.Length; ++k)
                    foreach (var p in new[] { arista[k], arista[k + 1] })
                    {
                        av[ia++] = (float)p.X; av[ia++] = (float)p.Y; av[ia++] = (float)p.Z;
                    }
            ar[si] = (a0, ia / 3 - a0);
        }
        MallaVertices = mv;
        AristasVertices = av;
        MallaRangos = mr;
        AristasRangos = ar;
        _centroTodo = (mn + mx) * 0.5;
        _radioTodo = Math.Max(10, (mx - mn).Norma / 2);
        Encuadrar();
    }

    /// <summary>Centro y tamaño de la vista: todo el conjunto o, si hay piezas resaltadas, solo ellas.</summary>
    private void Encuadrar()
    {
        _centro = _centroTodo;
        _radio = _radioTodo;
        var d = Diseno;
        if (d == null) return;
        List<Solido3D> sel;
        if (Resaltar is { Count: > 0 }) sel = d.Solidos.Where(Resaltada).ToList();
        else if (Termico != null) sel = d.Solidos.Where(s => s.Rol is "prisma" or "base" or "muestra" or "termometro").ToList();
        else return;
        if (sel.Count == 0 || sel.Count == d.Solidos.Count) return;
        V3 mn = new(sel.Min(s => s.Min.X), sel.Min(s => s.Min.Y), sel.Min(s => s.Min.Z));
        V3 mx = new(sel.Max(s => s.Max.X), sel.Max(s => s.Max.Y), sel.Max(s => s.Max.Z));
        _centro = (mn + mx) * 0.5;
        _radio = Math.Max(30, (mx - mn).Norma / 2 * (Resaltar is { Count: > 0 } ? 1.3 : 0.75));
        _zoom = 1;
        _pan = default;
    }

    // ---- cámara ----
    private double _theta, _phi, _zoom = 1;
    private Vector _pan;
    private V3 _f, _r, _u;

    private void AplicarPreset()
    {
        (double t, double p) = Preset switch
        {
            "Frontal" => (0.0, 0.0),
            "Superior" => (0.0, 90.0),
            "Lateral" => (-90.0, 0.0),
            _ => (-35.0, 24.0),
        };
        _theta = t * Math.PI / 180;
        _phi = p * Math.PI / 180;
        _zoom = 1;
        _pan = default;
        Refrescar();
    }

    private void Base()
    {
        double ct = Math.Cos(_theta), st = Math.Sin(_theta), cp = Math.Cos(_phi), sp = Math.Sin(_phi);
        _f = new V3(-st * cp, -ct * cp, -sp);
        _r = new V3(ct, -st, 0);
        _u = _f.Cross(_r).Unit();
    }

    private double Escala => Math.Min(Bounds.Width, Bounds.Height) / (2.1 * _radio) * _zoom;
    private double DistanciaCamara => 3.2 * _radio;

    private (Point p, double z) Proy(V3 w)
    {
        var v = w - _centro;
        double x = v.Dot(_r), y = v.Dot(_u), z = v.Dot(_f);
        double k = 1;
        if (Conica)
        {
            double D = DistanciaCamara;
            k = D / Math.Max(0.1 * D, D + z);
        }
        double s = Escala * k;
        return (new Point(Bounds.Width / 2 + _pan.X + s * x, Bounds.Height / 2 + _pan.Y - s * y), z);
    }

    /// <summary>
    /// Matriz mundo → recorte (columnas, como la espera OpenGL) equivalente a <see cref="Proy"/>: la tarjeta y las
    /// etiquetas o la selección coinciden al píxel. La profundidad va del plano cercano al lejano de la esfera que
    /// contiene el conjunto.
    /// </summary>
    internal float[] MatrizRecorte()
    {
        Base();
        double W = Math.Max(1, Bounds.Width) / 2, H = Math.Max(1, Bounds.Height) / 2, s = Escala;
        // Profundidad (z de vista) que puede ocupar el conjunto, con margen para el láser y la pantalla.
        double alcance = ((_centro - _centroTodo).Norma + _radioTodo) * 1.6 + 10;
        double[] rw, rx, ry, rz;
        if (Conica)
        {
            double D = DistanciaCamara;
            double wn = Math.Max(0.02 * D, D - alcance) / D, wf = (D + alcance) / D;
            double B = -2 / (1 / wn - 1 / wf), A = 1 - B / wf;
            rw = new[] { _f.X / D, _f.Y / D, _f.Z / D, 1 };
            rx = new[] { (s * _r.X + _pan.X * _f.X / D) / W, (s * _r.Y + _pan.X * _f.Y / D) / W, (s * _r.Z + _pan.X * _f.Z / D) / W, _pan.X / W };
            ry = new[] { (s * _u.X - _pan.Y * _f.X / D) / H, (s * _u.Y - _pan.Y * _f.Y / D) / H, (s * _u.Z - _pan.Y * _f.Z / D) / H, -_pan.Y / H };
            rz = new[] { A * rw[0], A * rw[1], A * rw[2], A * rw[3] + B };
        }
        else
        {
            double zn = -alcance, zf = alcance;
            rw = new double[] { 0, 0, 0, 1 };
            rx = new[] { s * _r.X / W, s * _r.Y / W, s * _r.Z / W, _pan.X / W };
            ry = new[] { s * _u.X / H, s * _u.Y / H, s * _u.Z / H, -_pan.Y / H };
            double k = 2 / (zf - zn);
            rz = new[] { k * _f.X, k * _f.Y, k * _f.Z, -(zn + zf) / (zf - zn) };
        }
        // Las filas actúan sobre (w − centro, 1): se pasa la traslación al término constante.
        var m = new float[16];
        var filas = new[] { rx, ry, rz, rw };
        for (int fila = 0; fila < 4; ++fila)
        {
            var R = filas[fila];
            double cte = R[3] - (R[0] * _centro.X + R[1] * _centro.Y + R[2] * _centro.Z);
            m[0 * 4 + fila] = (float)R[0];
            m[1 * 4 + fila] = (float)R[1];
            m[2 * 4 + fila] = (float)R[2];
            m[3 * 4 + fila] = (float)cte;
        }
        return m;
    }

    /// <summary>Dirección de la luz (mundo), fija respecto a la cámara.</summary>
    internal V3 Luz()
    {
        Base();
        return (_f * -0.55 + _u * 0.65 - _r * 0.35).Unit();
    }

    /// <summary>Profundidad de vista de un punto (mayor = más lejos).</summary>
    internal double ProfundidadVista(V3 w) => (w - _centro).Dot(_f);

    internal bool Simulacion => Optica != null || (Termico != null && Termico.Instantaneas.Count > 0);

    /// <summary>Color y opacidad con que se dibuja un sólido (atenuado si no está resaltado o hay simulación).</summary>
    internal (Color color, double alfa) Apariencia(Solido3D s)
    {
        double a = s.Alfa;
        Color c = s.Color;
        if (!Resaltada(s))
        {
            byte g = (byte)(0.3 * s.Color.R + 0.59 * s.Color.G + 0.11 * s.Color.B);
            return (Color.FromRgb(g, g, g), 0.10);
        }
        if (Simulacion) a *= s.Rol is not ("panel" or "soporte") ? 0.55 : (s.Rol == "panel" ? 0.12 : 0.35);
        return (c, Math.Clamp(a, 0, 1));
    }

    // ---- entrada ----
    private Point? _arrastre;
    private bool _desplazando;

    protected override void OnPointerPressed(PointerPressedEventArgs e)
    {
        if (e.ClickCount == 2)
        {
            AplicarPreset();
            return;
        }
        var pt = e.GetCurrentPoint(this);
        _desplazando = pt.Properties.IsRightButtonPressed || pt.Properties.IsMiddleButtonPressed || e.KeyModifiers.HasFlag(KeyModifiers.Shift);
        _arrastre = pt.Position;
        e.Pointer.Capture(this);
    }

    protected override void OnPointerReleased(PointerReleasedEventArgs e)
    {
        _arrastre = null;
        e.Pointer.Capture(null);
    }

    protected override void OnPointerMoved(PointerEventArgs e)
    {
        var q = e.GetPosition(this);
        if (_arrastre is { } a)
        {
            var dlt = q - a;
            if (_desplazando) _pan += dlt;
            else
            {
                _theta -= dlt.X * 0.008;
                _phi = Math.Clamp(_phi + dlt.Y * 0.008, -Math.PI / 2, Math.PI / 2);
            }
            _arrastre = q;
            Refrescar();
            return;
        }
        Info = Identificar(q);
    }

    protected override void OnPointerExited(PointerEventArgs e) => Info = "";

    protected override void OnPointerWheelChanged(PointerWheelEventArgs e)
    {
        _zoom = Math.Clamp(_zoom * (e.Delta.Y > 0 ? 1.15 : 1 / 1.15), 0.2, 40);
        Refrescar();
        e.Handled = true;
    }

    // ---- identificación de la pieza bajo el puntero ----
    private const string Ayuda = "Arrastrar: girar · botón derecho o Mayús: desplazar · rueda: zoom · doble clic: vista inicial";

    /// <summary>La pieza visible más cercana bajo el puntero (triángulo a triángulo, con la misma proyección).</summary>
    private string Identificar(Point q)
    {
        var d = Diseno;
        if (d == null || _triSolido.Length == 0) return "";
        Base();
        var visible = new bool[d.Solidos.Count];
        for (int i = 0; i < visible.Length; ++i) visible[i] = Apariencia(d.Solidos[i]).alfa > 0.05;
        int mejor = -1;
        double zMejor = double.PositiveInfinity;
        for (int t = 0; t < _triSolido.Length; ++t)
        {
            int si = _triSolido[t];
            if (!visible[si]) continue;
            V3 A = _triP[3 * t], B = _triP[3 * t + 1], C = _triP[3 * t + 2];
            if (Corte && A.Y > CorteY && B.Y > CorteY && C.Y > CorteY) continue;
            var (pa, za) = Proy(A);
            var (pb, zb) = Proy(B);
            var (pc, zc) = Proy(C);
            double den = (pb.Y - pc.Y) * (pa.X - pc.X) + (pc.X - pb.X) * (pa.Y - pc.Y);
            if (Math.Abs(den) < 1e-12) continue;
            double l1 = ((pb.Y - pc.Y) * (q.X - pc.X) + (pc.X - pb.X) * (q.Y - pc.Y)) / den;
            double l2 = ((pc.Y - pa.Y) * (q.X - pc.X) + (pa.X - pc.X) * (q.Y - pc.Y)) / den;
            double l3 = 1 - l1 - l2;
            if (l1 < 0 || l2 < 0 || l3 < 0) continue;
            double z = l1 * za + l2 * zb + l3 * zc;
            if (Corte && (l1 * A.Y + l2 * B.Y + l3 * C.Y) > CorteY) continue;
            if (z < zMejor)
            {
                zMejor = z;
                mejor = si;
            }
        }
        if (mejor < 0) return Ayuda;
        var s = d.Solidos[mejor];
        if (s.Grupo != s.Nombre) return $"{s.Grupo} — {s.Descripcion}";
        return $"{s.Nombre} ({s.Rol}{(s.Material.Length > 0 ? ", " + s.Material : "")}) — {s.Descripcion}";
    }

    internal bool Resaltada(Solido3D s)
    {
        var r = Resaltar;
        return r == null || r.Count == 0 || r.Contains(s.Nombre) || r.Contains(s.Rol) || r.Contains(s.Grupo);
    }

    // ---- dibujo ----
    internal Color FondoArriba => Estilo.Fondo(this);
    internal Color FondoAbajo => Estilo.Oscuro(this) ? Color.FromRgb(18, 20, 24) : Color.FromRgb(222, 228, 236);

    /// <summary>Escena completa con el pintor (fondo incluido); la dibuja el control <see cref="Pintado"/>.</summary>
    private void DibujarPintor(DrawingContext ctx)
    {
        ctx.FillRectangle(new LinearGradientBrush
        {
            StartPoint = new RelativePoint(0, 0, RelativeUnit.Relative), EndPoint = new RelativePoint(0, 1, RelativeUnit.Relative),
            GradientStops = { new GradientStop(FondoArriba, 0), new GradientStop(FondoAbajo, 1) },
        }, new Rect(Bounds.Size));
        RenderPintor(ctx);
    }

    /// <summary>Lo que va encima de la escena: aviso sin diseño, etiquetas, escala del mapa térmico y ejes.</summary>
    private void DibujarSuperposicion(DrawingContext ctx)
    {
        var d = Diseno;
        var tinta = new SolidColorBrush(Estilo.Tinta(this));
        if (d == null || d.Solidos.Count == 0)
        {
            if (!_pintor)
                ctx.FillRectangle(new SolidColorBrush(FondoArriba), new Rect(Bounds.Size));
            ctx.DrawText(new FormattedText(d == null ? "Sin diseño" : "El diseño no tiene malla 3D: vuelva a exportarlo desde el CAD (exportar_diseno.py)",
                CultureInfo.CurrentCulture, FlowDirection.LeftToRight, Typeface.Default, 13, tinta), new Point(16, 16));
            return;
        }
        Base();
        if (Etiquetas && Resaltar is { Count: > 0 })
        {
            var fondo = Estilo.Fondo(this);
            var usadas = new List<Rect>();
            // Una etiqueta por componente (las piezas de una placa comparten grupo); los cables no se etiquetan.
            var grupos = d.Solidos.Where(s => Resaltada(s) && s.Rol != "cable" && s.Rol != "panel").GroupBy(s => s.Grupo)
                .Select(g => (nombre: g.Key, c: (new V3(g.Min(s => s.Min.X), g.Min(s => s.Min.Y), g.Min(s => s.Min.Z)) +
                                                 new V3(g.Max(s => s.Max.X), g.Max(s => s.Max.Y), g.Max(s => s.Max.Z))) * 0.5));
            foreach (var (nombre, c) in grupos.OrderBy(g => Proy(g.c).p.Y))
            {
                var p = Proy(c).p;
                var ft = new FormattedText(nombre, CultureInfo.CurrentCulture, FlowDirection.LeftToRight,
                    new Typeface(Typeface.Default.FontFamily, FontStyle.Normal, FontWeight.SemiBold), 12, tinta);
                var r = new Rect(p.X + 40, p.Y - 40, ft.Width + 8, ft.Height + 4);
                while (usadas.Any(u => u.Intersects(r))) r = r.Translate(new Vector(0, r.Height + 4));
                usadas.Add(r);
                ctx.DrawLine(new Pen(tinta, 1), p, new Point(r.X, r.Bottom));
                ctx.DrawEllipse(tinta, null, p, 2.5, 2.5);
                ctx.FillRectangle(new SolidColorBrush(Estilo.ConAlfa(fondo, 0.85)), r, 3);
                ctx.DrawText(ft, new Point(r.X + 4, r.Y + 2));
            }
        }
        var term = Termico;
        if (term != null && term.Instantaneas.Count > 0)
        {
            Mapa.Generar(term, Instantanea, Campo, Capa);  // fija RangoActual (si ya está hecho, no cuesta nada)
            Mapa.DibujarEscala(ctx, this, new Rect(Bounds.Size));
        }
        DibujarEjes(ctx);
    }

    private void DibujarEjes(DrawingContext ctx)
    {
        var o = new Point(40, Bounds.Height - 40);
        foreach (var (v, n, c) in new[] { (new V3(1, 0, 0), "x", Colors.IndianRed), (new V3(0, 1, 0), "y", Colors.SeaGreen), (new V3(0, 0, 1), "z", Colors.RoyalBlue) })
        {
            var p = o + new Point(v.Dot(_r), -v.Dot(_u)) * 24;
            ctx.DrawLine(new Pen(new SolidColorBrush(c), 2), o, p);
            ctx.DrawText(new FormattedText(n, CultureInfo.CurrentCulture, FlowDirection.LeftToRight, Typeface.Default, 11, new SolidColorBrush(c)), p + new Point(2, -8));
        }
    }

    /// <summary>Capa transparente sobre la escena para lo que dibuja Avalonia (texto, ejes, escala).</summary>
    private sealed class Superposicion : Control
    {
        private readonly Vista3D _v;
        public Superposicion(Vista3D v) => _v = v;
        public override void Render(DrawingContext ctx) => _v.DibujarSuperposicion(ctx);
    }

    /// <summary>Escena dibujada con el pintor (sin OpenGL), debajo de la superposición.</summary>
    private sealed class Pintado : Control
    {
        private readonly Vista3D _v;
        public Pintado(Vista3D v) => _v = v;
        public override void Render(DrawingContext ctx)
        {
            long t0 = System.Diagnostics.Stopwatch.GetTimestamp();
            _v.DibujarPintor(ctx);
            _v.AnotarFotograma(System.Diagnostics.Stopwatch.GetElapsedTime(t0).TotalMilliseconds);
        }
    }
}
