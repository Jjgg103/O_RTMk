using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Media;
using ORTMk.Modelos;

namespace ORTMk.Vistas;

/// <summary>
/// Visor 3D del diseño exportado del CAD (mallas de FreeCAD), dibujado por el algoritmo del pintor con sombreado
/// difuso y transparencias. Puede cortar el conjunto por el plano del láser (y = 0) y colocar en ese plano el mapa
/// térmico o el abanico láser calculados por el motor. Arrastrar: girar · botón derecho o Mayús: desplazar ·
/// rueda: zoom · doble clic: vista inicial.
/// </summary>
public sealed class Vista3D : Control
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

    static Vista3D()
    {
        AffectsRender<Vista3D>(DisenoProperty, OpticaProperty, TermicoProperty, InstantaneaProperty, CampoProperty, CapaProperty,
            PresetProperty, ConicaProperty, CorteProperty, ResaltarProperty, EtiquetasProperty);
    }

    public Vista3D()
    {
        ClipToBounds = true;
        RenderOptions.SetBitmapInterpolationMode(this, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        ActualThemeVariantChanged += (_, _) => InvalidateVisual();
        AplicarPreset();
    }

    // ---- geometría preparada ----
    private sealed record Cara(int Solido, V3[] P, V3 N);
    private List<Cara> _caras = new();
    private List<(int solido, V3 a, V3 b)> _segmentos = new();
    private V3 _centro;
    private double _radio = 100;
    private readonly GeneradorMapa _mapa = new();

    protected override void OnPropertyChanged(AvaloniaPropertyChangedEventArgs change)
    {
        base.OnPropertyChanged(change);
        if (change.Property == DisenoProperty || change.Property == CorteProperty) Preparar();
        if (change.Property == PresetProperty || change.Property == DisenoProperty) AplicarPreset();
        if (change.Property == ResaltarProperty || change.Property == DisenoProperty || change.Property == TermicoProperty) Encuadrar();
    }

    private const double CorteY = 0.0;

    private void Preparar()
    {
        _caras = new();
        _segmentos = new();
        var d = Diseno;
        if (d == null || d.Solidos.Count == 0) return;
        V3 mn = new(1e300, 1e300, 1e300), mx = new(-1e300, -1e300, -1e300);
        for (int si = 0; si < d.Solidos.Count; ++si)
        {
            var s = d.Solidos[si];
            if (s.Rol != "panel")
            {
                mn = new V3(Math.Min(mn.X, s.Min.X), Math.Min(mn.Y, s.Min.Y), Math.Min(mn.Z, s.Min.Z));
                mx = new V3(Math.Max(mx.X, s.Max.X), Math.Max(mx.Y, s.Max.Y), Math.Max(mx.Z, s.Max.Z));
            }
            for (int k = 0; k + 2 < s.Triangulos.Length; k += 3)
            {
                var tri = new[] { s.Vertices[s.Triangulos[k]], s.Vertices[s.Triangulos[k + 1]], s.Vertices[s.Triangulos[k + 2]] };
                var n = (tri[1] - tri[0]).Cross(tri[2] - tri[0]).Unit();
                // Los triángulos grandes (panel, pantalla) se subdividen: el orden por profundidad del algoritmo del
                // pintor usa el centroide y fallaría con piezas pequeñas delante de caras enormes.
                foreach (var t in Subdividir(tri, 20.0, 0))
                {
                    var poly = Corte ? Recortar(t) : t;
                    if (poly.Length >= 3) _caras.Add(new Cara(si, poly, n));
                }
            }
            foreach (var a in s.Aristas)
                for (int k = 0; k + 1 < a.Length; ++k)
                {
                    var (p, q) = (a[k], a[k + 1]);
                    if (Corte)
                    {
                        if (p.Y > CorteY && q.Y > CorteY) continue;
                        if (p.Y > CorteY) p = q + (p - q) * ((CorteY - q.Y) / (p.Y - q.Y));
                        else if (q.Y > CorteY) q = p + (q - p) * ((CorteY - p.Y) / (q.Y - p.Y));
                    }
                    _segmentos.Add((si, p, q));
                }
        }
        _centroTodo = (mn + mx) * 0.5;
        _radioTodo = Math.Max(10, (mx - mn).Norma / 2);
        Encuadrar();
    }

    private V3 _centroTodo;
    private double _radioTodo = 100;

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

    private static IEnumerable<V3[]> Subdividir(V3[] t, double maxLado, int nivel)
    {
        double l0 = (t[1] - t[0]).Norma, l1 = (t[2] - t[1]).Norma, l2 = (t[0] - t[2]).Norma;
        if (Math.Max(l0, Math.Max(l1, l2)) <= maxLado || nivel > 14)
        {
            yield return t;
            yield break;
        }
        // Parte el lado más largo por la mitad.
        int k = l0 >= l1 && l0 >= l2 ? 0 : (l1 >= l2 ? 1 : 2);
        V3 a = t[k], b = t[(k + 1) % 3], c = t[(k + 2) % 3], m = (a + b) * 0.5;
        foreach (var x in Subdividir(new[] { a, m, c }, maxLado, nivel + 1)) yield return x;
        foreach (var x in Subdividir(new[] { m, b, c }, maxLado, nivel + 1)) yield return x;
    }

    /// <summary>Recorte de Sutherland–Hodgman de un polígono por el semiespacio y ≤ 0.</summary>
    private static V3[] Recortar(V3[] poly)
    {
        var r = new List<V3>(5);
        for (int i = 0; i < poly.Length; ++i)
        {
            var a = poly[i];
            var b = poly[(i + 1) % poly.Length];
            bool ina = a.Y <= CorteY + 1e-9, inb = b.Y <= CorteY + 1e-9;
            if (ina) r.Add(a);
            if (ina != inb) r.Add(a + (b - a) * ((CorteY - a.Y) / (b.Y - a.Y)));
        }
        return r.ToArray();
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
        InvalidateVisual();
    }

    private void Base()
    {
        double ct = Math.Cos(_theta), st = Math.Sin(_theta), cp = Math.Cos(_phi), sp = Math.Sin(_phi);
        _f = new V3(-st * cp, -ct * cp, -sp);
        _r = new V3(ct, -st, 0);
        _u = _f.Cross(_r).Unit();
    }

    private double Escala => Math.Min(Bounds.Width, Bounds.Height) / (2.1 * _radio) * _zoom;

    private (Point p, double z) Proy(V3 w)
    {
        var v = w - _centro;
        double x = v.Dot(_r), y = v.Dot(_u), z = v.Dot(_f);
        double k = 1;
        if (Conica)
        {
            double D = 3.2 * _radio;
            k = D / Math.Max(0.1 * D, D + z);
        }
        double s = Escala * k;
        return (new Point(Bounds.Width / 2 + _pan.X + s * x, Bounds.Height / 2 + _pan.Y - s * y), z);
    }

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
            InvalidateVisual();
            return;
        }
        Info = Identificar(q);
    }

    protected override void OnPointerExited(PointerEventArgs e) => Info = "";

    protected override void OnPointerWheelChanged(PointerWheelEventArgs e)
    {
        _zoom = Math.Clamp(_zoom * (e.Delta.Y > 0 ? 1.15 : 1 / 1.15), 0.2, 40);
        InvalidateVisual();
        e.Handled = true;
    }

    // ---- identificación de la pieza bajo el puntero ----
    private readonly List<(Point[] pts, int solido)> _dibujadas = new();

    private string Identificar(Point q)
    {
        var d = Diseno;
        if (d == null) return "";
        for (int i = _dibujadas.Count - 1; i >= 0; --i)
        {
            var (pts, si) = _dibujadas[i];
            if (Dentro(pts, q))
            {
                var s = d.Solidos[si];
                if (s.Grupo != s.Nombre) return $"{s.Grupo} — {s.Descripcion}";
                return $"{s.Nombre} ({s.Rol}{(s.Material.Length > 0 ? ", " + s.Material : "")}) — {s.Descripcion}";
            }
        }
        return "Arrastrar: girar · botón derecho o Mayús: desplazar · rueda: zoom · doble clic: vista inicial";
    }

    private static bool Dentro(Point[] poly, Point p)
    {
        bool dentro = false;
        for (int i = 0, j = poly.Length - 1; i < poly.Length; j = i++)
            if ((poly[i].Y > p.Y) != (poly[j].Y > p.Y) && p.X < (poly[j].X - poly[i].X) * (p.Y - poly[i].Y) / (poly[j].Y - poly[i].Y) + poly[i].X)
                dentro = !dentro;
        return dentro;
    }

    // ---- dibujo ----
    private bool Resaltada(Solido3D s)
    {
        var r = Resaltar;
        return r == null || r.Count == 0 || r.Contains(s.Nombre) || r.Contains(s.Rol) || r.Contains(s.Grupo);
    }

    private static StreamGeometry Geo(IReadOnlyList<Point> pts)
    {
        var g = new StreamGeometry();
        using var gc = g.Open();
        gc.BeginFigure(pts[0], true);
        for (int i = 1; i < pts.Count; ++i) gc.LineTo(pts[i]);
        gc.EndFigure(true);
        return g;
    }

    public override void Render(DrawingContext ctx)
    {
        var fondo = Estilo.Fondo(this);
        bool oscuro = Estilo.Oscuro(this);
        var fondo2 = oscuro ? Color.FromRgb(18, 20, 24) : Color.FromRgb(222, 228, 236);
        ctx.FillRectangle(new LinearGradientBrush
        {
            StartPoint = new RelativePoint(0, 0, RelativeUnit.Relative), EndPoint = new RelativePoint(0, 1, RelativeUnit.Relative),
            GradientStops = { new GradientStop(fondo, 0), new GradientStop(fondo2, 1) },
        }, new Rect(Bounds.Size));
        var d = Diseno;
        var tinta = new SolidColorBrush(Estilo.Tinta(this));
        if (d == null || d.Solidos.Count == 0)
        {
            ctx.DrawText(new FormattedText(d == null ? "Sin diseño" : "El diseño no tiene malla 3D: vuelva a exportarlo desde el CAD (exportar_diseno.py)",
                CultureInfo.CurrentCulture, FlowDirection.LeftToRight, Typeface.Default, 13, tinta), new Point(16, 16));
            return;
        }
        if (_caras.Count == 0) Preparar();
        Base();
        var luz = (_f * -0.55 + _u * 0.65 - _r * 0.35).Unit();
        bool simulacion = Optica != null || (Termico != null && Termico.Instantaneas.Count > 0);

        // Elementos: 0 = cara, 1 = tramo del abanico, 2 = plano térmico.
        var items = new List<(double z, int tipo, int idx, Point[] pts)>(_caras.Count + 2000);
        for (int i = 0; i < _caras.Count; ++i)
        {
            var c = _caras[i];
            var pts = new Point[c.P.Length];
            double z = 0;
            for (int k = 0; k < pts.Length; ++k)
            {
                var (p, zz) = Proy(c.P[k]);
                pts[k] = p;
                z += zz;
            }
            items.Add((z / pts.Length, 0, i, pts));
        }
        List<Abanico.Tramo>? tramos = null;
        if (Optica is { } o)
        {
            tramos = Abanico.Tramos(o, 0.5);
            for (int i = 0; i < tramos.Count; ++i)
            {
                var t = tramos[i];
                var w = new[] { t.A, t.B, t.C, t.D }.Select(p => Proy(new V3(p.X, 0, p.Y))).ToArray();
                items.Add((w.Average(x => x.z) - 0.01, 1, i, w.Select(x => x.p).ToArray()));
            }
        }
        var term = Termico;
        if (term != null && term.Instantaneas.Count > 0)
        {
            double xc = term.X0 + term.Nx * term.Dx / 2, zc = term.Z0 + term.Nz * term.Dx / 2;
            items.Add((Proy(new V3(xc, 0, zc)).z - 0.02, 2, 0, Array.Empty<Point>()));
        }
        items.Sort((a, b) => b.z.CompareTo(a.z));

        _dibujadas.Clear();
        foreach (var it in items)
        {
            if (it.tipo == 0)
            {
                var c = _caras[it.idx];
                var s = d.Solidos[c.Solido];
                double luzN = Math.Abs(c.N.Dot(luz));
                double sh = 0.42 + 0.58 * luzN;
                double a = s.Alfa;
                Color baseC = s.Color;
                if (!Resaltada(s))
                {
                    byte g = (byte)(0.3 * s.Color.R + 0.59 * s.Color.G + 0.11 * s.Color.B);
                    baseC = Color.FromRgb(g, g, g);
                    a = 0.10;
                }
                else if (simulacion && s.Rol is not ("panel" or "soporte")) a *= 0.55;
                else if (simulacion) a *= s.Rol == "panel" ? 0.12 : 0.35;
                var col = Color.FromArgb((byte)(255 * Math.Clamp(a, 0, 1)), (byte)Math.Min(255, baseC.R * sh), (byte)Math.Min(255, baseC.G * sh),
                    (byte)Math.Min(255, baseC.B * sh));
                // Caras traseras de piezas opacas: ocultas (evita dientes de sierra en los bordes del panel).
                if (a > 0.9 && c.N.Dot(_f) > 0.05) continue;
                var brush = new SolidColorBrush(col);
                // Un trazo del mismo color tapa las rendijas de antialiasing entre triángulos opacos.
                ctx.DrawGeometry(brush, a > 0.9 ? new Pen(brush, 1.0) : null, Geo(it.pts));
                if (a > 0.05) _dibujadas.Add((it.pts, c.Solido));
            }
            else if (it.tipo == 1 && tramos != null)
            {
                var t = tramos[it.idx];
                ctx.DrawGeometry(new SolidColorBrush(Estilo.ConAlfa(Estilo.Haz(t.Pantalla), t.Opacidad)), null, Geo(it.pts));
            }
            else if (it.tipo == 2 && term != null)
            {
                var bmp = _mapa.Generar(term, Instantanea, Campo, Capa);
                double ztop = term.Z0 + term.Nz * term.Dx, xr = term.X0 + term.Nx * term.Dx;
                var A = Proy(new V3(term.X0, 0, ztop)).p;
                var B = Proy(new V3(xr, 0, ztop)).p;
                var C = Proy(new V3(term.X0, 0, term.Z0)).p;
                double W = term.Nx, H = term.Nz;
                var m = new Matrix((B.X - A.X) / W, (B.Y - A.Y) / W, (C.X - A.X) / H, (C.Y - A.Y) / H, A.X, A.Y);
                using (ctx.PushTransform(m))
                    ctx.DrawImage(bmp, new Rect(0, 0, W, H));
            }
        }

        // Aristas.
        var arista = Estilo.Aristas(this);
        var penes = new Dictionary<bool, Pen>
        {
            [true] = new Pen(new SolidColorBrush(arista), 0.8),
            [false] = new Pen(new SolidColorBrush(Estilo.ConAlfa(arista, arista.A / 255.0 * 0.25)), 0.6),
        };
        foreach (var (si, a, b) in _segmentos)
            ctx.DrawLine(penes[Resaltada(d.Solidos[si])], Proy(a).p, Proy(b).p);

        // Etiquetas de las piezas resaltadas.
        if (Etiquetas && Resaltar is { Count: > 0 })
        {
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

        if (term != null && term.Instantaneas.Count > 0) _mapa.DibujarEscala(ctx, this, new Rect(Bounds.Size));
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
}
