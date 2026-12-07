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

/// <summary>Paleta tipo «turbo» para mapas de temperatura y divergente para variaciones.</summary>
public static class Paleta
{
    private static readonly (double t, byte r, byte g, byte b)[] Turbo =
    {
        (0.00, 48, 18, 59), (0.13, 70, 107, 227), (0.25, 40, 187, 236), (0.38, 49, 242, 153), (0.50, 162, 252, 60),
        (0.63, 237, 208, 58), (0.75, 251, 128, 34), (0.88, 213, 52, 9), (1.00, 122, 4, 3),
    };

    public static Color En(double t)
    {
        if (double.IsNaN(t)) return Colors.Transparent;
        t = Math.Clamp(t, 0, 1);
        for (int i = 1; i < Turbo.Length; ++i)
            if (t <= Turbo[i].t)
            {
                var a = Turbo[i - 1];
                var b = Turbo[i];
                double f = (t - a.t) / (b.t - a.t);
                return Color.FromRgb((byte)(a.r + f * (b.r - a.r)), (byte)(a.g + f * (b.g - a.g)), (byte)(a.b + f * (b.b - a.b)));
            }
        return Color.FromRgb(122, 4, 3);
    }

    public static Color Divergente(double t)
    {
        t = Math.Clamp(t, -1, 1);
        return t < 0
            ? Color.FromRgb((byte)(255 + t * (255 - 33)), (byte)(255 + t * (255 - 102)), (byte)(255 + t * (255 - 172)))
            : Color.FromRgb((byte)(255 - t * (255 - 178)), (byte)(255 - t * (255 - 24)), (byte)(255 - t * (255 - 43)));
    }
}

/// <summary>
/// Vista plana: la sección del CAD por el plano del láser (y = 0) con las piezas en su color, el láser, la varilla, la
/// pantalla y la sonda; encima, el abanico del motor (continuo y translúcido) y/o el mapa térmico.
/// Rueda: zoom; arrastrar: desplazar; doble clic: encuadrar.
/// </summary>
public sealed class Escena : Control
{
    public static readonly StyledProperty<Diseno?> DisenoProperty = AvaloniaProperty.Register<Escena, Diseno?>(nameof(Diseno));
    public static readonly StyledProperty<ResultadoOptico?> OpticaProperty = AvaloniaProperty.Register<Escena, ResultadoOptico?>(nameof(Optica));
    public static readonly StyledProperty<ResultadoTermico?> TermicoProperty = AvaloniaProperty.Register<Escena, ResultadoTermico?>(nameof(Termico));
    public static readonly StyledProperty<int> InstantaneaProperty = AvaloniaProperty.Register<Escena, int>(nameof(Instantanea));
    public static readonly StyledProperty<Campo> CampoProperty = AvaloniaProperty.Register<Escena, Campo>(nameof(Campo));
    public static readonly StyledProperty<string> CapaProperty = AvaloniaProperty.Register<Escena, string>(nameof(Capa), "");
    public static readonly StyledProperty<bool> VerTodoProperty = AvaloniaProperty.Register<Escena, bool>(nameof(VerTodo));
    public static readonly StyledProperty<string> InfoProperty =
        AvaloniaProperty.Register<Escena, string>(nameof(Info), "", defaultBindingMode: Avalonia.Data.BindingMode.OneWayToSource);

    public Diseno? Diseno { get => GetValue(DisenoProperty); set => SetValue(DisenoProperty, value); }
    public ResultadoOptico? Optica { get => GetValue(OpticaProperty); set => SetValue(OpticaProperty, value); }
    public ResultadoTermico? Termico { get => GetValue(TermicoProperty); set => SetValue(TermicoProperty, value); }
    public int Instantanea { get => GetValue(InstantaneaProperty); set => SetValue(InstantaneaProperty, value); }
    public Campo Campo { get => GetValue(CampoProperty); set => SetValue(CampoProperty, value); }
    public string Capa { get => GetValue(CapaProperty); set => SetValue(CapaProperty, value); }
    public bool VerTodo { get => GetValue(VerTodoProperty); set => SetValue(VerTodoProperty, value); }
    public string Info { get => GetValue(InfoProperty); set => SetValue(InfoProperty, value); }

    static Escena()
    {
        AffectsRender<Escena>(DisenoProperty, OpticaProperty, TermicoProperty, InstantaneaProperty, CampoProperty, CapaProperty, VerTodoProperty);
    }

    private readonly GeneradorMapa _mapa = new();

    public Escena()
    {
        ClipToBounds = true;
        RenderOptions.SetBitmapInterpolationMode(this, Avalonia.Media.Imaging.BitmapInterpolationMode.None);
        ActualThemeVariantChanged += (_, _) => InvalidateVisual();
    }

    // ---- transformación mundo (mm) ↔ pantalla ----
    private double _zoom = 1;
    private Vector _pan;
    private double _s = 1, _ox, _oy;
    private Point? _arrastre;

    protected override void OnPropertyChanged(AvaloniaPropertyChangedEventArgs change)
    {
        base.OnPropertyChanged(change);
        if (change.Property == DisenoProperty || change.Property == VerTodoProperty)
        {
            _zoom = 1;
            _pan = default;
        }
    }

    private void Encuadrar()
    {
        var d = Diseno;
        Rect r = d == null ? new Rect(-30, -30, 60, 60) : (VerTodo ? d.LimitesTodo() : d.LimitesPiezas());
        r = r.Inflate(Math.Max(r.Width, r.Height) * 0.05 + 1);
        double w = Math.Max(10, Bounds.Width - 70), h = Math.Max(10, Bounds.Height - 20);
        _s = Math.Min(w / r.Width, h / r.Height) * _zoom;
        var c = r.Center;
        _ox = 10 + w / 2 - c.X * _s + _pan.X;
        _oy = 10 + h / 2 + c.Y * _s + _pan.Y;
    }

    private Point A(Point p) => new(_ox + p.X * _s, _oy - p.Y * _s);
    private Point Mundo(Point q) => new((q.X - _ox) / _s, (_oy - q.Y) / _s);

    protected override void OnPointerWheelChanged(PointerWheelEventArgs e)
    {
        var q = e.GetPosition(this);
        var antes = Mundo(q);
        _zoom = Math.Clamp(_zoom * (e.Delta.Y > 0 ? 1.2 : 1 / 1.2), 0.2, 200);
        Encuadrar();
        _pan += q - A(antes);
        InvalidateVisual();
        e.Handled = true;
    }

    protected override void OnPointerPressed(PointerPressedEventArgs e)
    {
        if (e.ClickCount == 2)
        {
            _zoom = 1;
            _pan = default;
            InvalidateVisual();
            return;
        }
        _arrastre = e.GetPosition(this);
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
            _pan += q - a;
            _arrastre = q;
            InvalidateVisual();
        }
        Info = Describir(Mundo(q));
    }

    protected override void OnPointerExited(PointerEventArgs e) => Info = "";

    private string Describir(Point w)
    {
        var cul = CultureInfo.CurrentCulture;
        var pos = string.Format(cul, "x = {0:0.00} mm, z = {1:0.00} mm", w.X, w.Y);
        var t = Termico;
        if (t != null && t.Instantaneas.Count > 0)
        {
            int i = (int)Math.Floor((w.X - t.X0) / t.Dx), j = (int)Math.Floor((w.Y - t.Z0) / t.Dx);
            if (i >= 0 && j >= 0 && i < t.Nx && j < t.Nz)
            {
                int c = j * t.Nx + i, p = t.Celda[c];
                if (p < 0) return pos + "   aire";
                var f = t.Instantaneas[Math.Clamp(Instantanea, 0, t.Instantaneas.Count - 1)];
                var pz = t.Piezas[p];
                return string.Format(cul, "{0}   {1} ({2})   T = {3:0.000} °C   ΔT = {4:+0.000;-0.000} K   |q| = {5:0.0} W/m²   k = {6:0.###} W/m·K",
                    pos, pz.Rol, pz.Material, f[c], f[c] - t.Instantaneas[0][c], GeneradorMapa.FlujoEn(t, f, i, j), pz.K);
            }
        }
        var d = Diseno;
        if (d != null)
        {
            foreach (var p in d.Piezas.OrderBy(p => p.Rol == "termometro" ? 0 : p.Rol == "muestra" ? 1 : 2))
                if (p.Poligonos.Any(poly => Dentro(poly, w)))
                    return $"{pos}   {p.Nombre}: {p.Rol}, {p.Material}";
            var s = w - d.PantallaOrigen;
            double sl = s.X * d.PantallaDir.X + s.Y * d.PantallaDir.Y;
            if (Math.Abs(s.X * d.PantallaDir.Y - s.Y * d.PantallaDir.X) < 3 && sl >= 0 && sl <= d.PantallaLongitud)
                return string.Format(cul, "{0}   regla: {1:0.0} mm", pos, sl);
        }
        return pos;
    }

    private static bool Dentro(Point[] poly, Point p)
    {
        bool dentro = false;
        for (int i = 0, j = poly.Length - 1; i < poly.Length; j = i++)
            if ((poly[i].Y > p.Y) != (poly[j].Y > p.Y) && p.X < (poly[j].X - poly[i].X) * (p.Y - poly[i].Y) / (poly[j].Y - poly[i].Y) + poly[i].X)
                dentro = !dentro;
        return dentro;
    }

    private FormattedText Txt(string s, double size = 11) =>
        new(s, CultureInfo.CurrentCulture, FlowDirection.LeftToRight, Typeface.Default, size, new SolidColorBrush(Estilo.Tinta(this)));

    private static Color ColorRol(Diseno d, string rol, string nombre)
    {
        var so = d.Solidos.FirstOrDefault(s => s.Nombre == nombre) ?? d.Solidos.FirstOrDefault(s => s.Rol == rol);
        return so == null ? Colors.LightGray : Estilo.ConAlfa(so.Color, Math.Max(0.35, so.Alfa * 0.85));
    }

    public override void Render(DrawingContext ctx)
    {
        ctx.FillRectangle(new SolidColorBrush(Estilo.Fondo(this)), new Rect(Bounds.Size));
        var d = Diseno;
        if (d == null)
        {
            ctx.DrawText(Txt("Sin diseño: abra un diseno.json exportado del CAD", 14), new Point(20, 20));
            return;
        }
        Encuadrar();
        var contorno = new Pen(new SolidColorBrush(Estilo.Contorno(this)), 1);
        var t = Termico;
        bool mapa = t != null && t.Instantaneas.Count > 0;

        if (mapa)
        {
            var bmp = _mapa.Generar(t!, Instantanea, Campo, Capa);
            ctx.DrawImage(bmp, new Rect(0, 0, t!.Nx, t.Nz), new Rect(A(new Point(t.X0, t.Z0 + t.Nz * t.Dx)), A(new Point(t.X0 + t.Nx * t.Dx, t.Z0))));
        }
        foreach (var p in d.Piezas)
            foreach (var poly in p.Poligonos)
                ctx.DrawGeometry(mapa ? null : new SolidColorBrush(ColorRol(d, p.Rol, p.Nombre)), contorno, Poligono(poly));

        // Láser y varilla (solo los modelos de láser).
        if (d.EsLaser)
        {
            var dir = d.LaserDir;
            var nrm = new Point(-dir.Y, dir.X);
            var cuerpo = new[] { d.LaserOrigen + nrm * 6, d.LaserOrigen - nrm * 6, d.LaserOrigen - nrm * 6 - dir * 35, d.LaserOrigen + nrm * 6 - dir * 35 };
            ctx.DrawGeometry(new SolidColorBrush(ColorRol(d, "laser", "Laser")), contorno, Poligono(cuerpo));
            if (d.HayVarilla)
                ctx.DrawEllipse(new SolidColorBrush(ColorRol(d, "varilla", "Varilla")), contorno, A(d.VarillaCentro), d.VarillaRadio * _s, d.VarillaRadio * _s);
        }
        else if (Optica is { Instrumento: true } oi) DibujarInstrumento(ctx, d, oi, contorno);

        // Abanico continuo.
        var o = Optica;
        if (o != null)
        {
            foreach (var tr in Abanico.Tramos(o))
                ctx.DrawGeometry(new SolidColorBrush(Estilo.ConAlfa(Estilo.Haz(tr), tr.Opacidad)), null, Poligono(new[] { tr.A, tr.B, tr.C, tr.D }));
            if (o.ZonaX1 > o.ZonaX0)
                ctx.DrawLine(new Pen(new SolidColorBrush(Color.FromRgb(255, 200, 0)), 3), A(new Point(o.ZonaX0, 0)), A(new Point(o.ZonaX1, 0)));
        }
        if (t != null && t.ZonaX1 > t.ZonaX0)
            ctx.DrawLine(new Pen(new SolidColorBrush(Color.FromArgb(200, 255, 255, 255)), 2, new DashStyle(new double[] { 2, 2 }, 0)),
                A(new Point(t.ZonaX0, 0)), A(new Point(t.ZonaX1, 0)));

        DibujarPantalla(ctx, d, o);

        if (d.HayTermometro)
        {
            var q = A(d.PuntaTermometro);
            ctx.DrawEllipse(Brushes.White, new Pen(Brushes.Black, 1.5), q, 4, 4);
            ctx.DrawText(Txt("sonda"), q + new Point(6, -16));
        }
        if (mapa) _mapa.DibujarEscala(ctx, this, new Rect(Bounds.Size));
        double mm = Math.Pow(10, Math.Floor(Math.Log10(120 / _s)));
        if (mm * _s < 40) mm *= 5;
        else if (mm * _s < 80) mm *= 2;
        var b0 = new Point(14, Bounds.Height - 14);
        ctx.DrawLine(new Pen(new SolidColorBrush(Estilo.Tinta(this)), 2), b0, b0 + new Point(mm * _s, 0));
        ctx.DrawText(Txt($"{mm:0.##} mm"), b0 + new Point(0, -16));
    }

    private StreamGeometry Poligono(IReadOnlyList<Point> poly)
    {
        var g = new StreamGeometry();
        using var gc = g.Open();
        gc.BeginFigure(A(poly[0]), true);
        for (int i = 1; i < poly.Count; ++i) gc.LineTo(A(poly[i]));
        gc.EndFigure(true);
        return g;
    }

    /// <summary>LED y lente del instrumento de luz reflejada (M3), con la colocación que da el motor.</summary>
    private void DibujarInstrumento(DrawingContext ctx, Diseno d, ResultadoOptico o, Pen contorno)
    {
        var tinta = new SolidColorBrush(Estilo.Tinta(this));
        // LED: un cuadrito ámbar en su posición, con el eje hacia el prisma.
        var e = o.LedEje;
        var t = new Point(-e.Y, e.X);
        var led = new[] { o.LedPos + t * 2.5, o.LedPos - t * 2.5, o.LedPos - t * 2.5 + e * 6, o.LedPos + t * 2.5 + e * 6 };
        ctx.DrawGeometry(new SolidColorBrush(Estilo.Espectro(o.LongitudOnda > 0 ? o.LongitudOnda : 589.3)), contorno, Poligono(led));
        ctx.DrawText(Txt("LED 589 nm"), A(o.LedPos + e * 7) + new Point(4, -8));
        // Lente: segmento de su apertura, perpendicular al eje, con dos flechas (convergente).
        if (o.AperturaLente > 0)
        {
            var ax = o.LenteEje;
            var pl = new Point(-ax.Y, ax.X) * (o.AperturaLente / 2);
            var lente = new Pen(new SolidColorBrush(Color.FromRgb(120, 200, 255)), 3);
            ctx.DrawLine(lente, A(o.LenteCentro - pl), A(o.LenteCentro + pl));
            ctx.DrawText(Txt($"lente f = {o.FocalLente:0.#} mm"), A(o.LenteCentro + pl) + new Point(6, -8));
        }
    }

    private void DibujarPantalla(DrawingContext ctx, Diseno d, ResultadoOptico? o)
    {
        var tinta = new SolidColorBrush(Estilo.Tinta(this));
        // Pantalla con regla (M1), sensor de línea del diseño (M2) o, en el instrumento (M3), el sensor que coloca el motor.
        bool sensorMotor = o is { Instrumento: true, SensorLongitud: > 0 };
        var origen = sensorMotor ? o!.SensorOrigen : d.PantallaOrigen;
        var u = sensorMotor ? o!.SensorDir : d.PantallaDir;
        double largo = sensorMotor ? o!.SensorLongitud : d.PantallaLongitud;
        if (!(largo > 0)) return;
        var n = new Point(-u.Y, u.X);
        var haciaPrisma = new Point(0, 0) - origen;
        if (n.X * haciaPrisma.X + n.Y * haciaPrisma.Y < 0) n = -n;
        Point P(double s, double off = 0) => origen + u * s + n * off;
        ctx.DrawLine(new Pen(new SolidColorBrush(sensorMotor ? Color.FromRgb(60, 60, 60) : ColorRol(d, "pantalla", "Pantalla")), 4), A(P(0)), A(P(largo)));
        ctx.DrawLine(new Pen(tinta, 1), A(P(0)), A(P(largo)));
        double paso = _s >= 4 ? 1 : (_s >= 1 ? 5 : 10);
        for (double s = 0; s <= largo + 1e-9; s += paso)
        {
            bool grande = Math.Abs(s % 10) < 1e-6;
            ctx.DrawLine(new Pen(tinta, 1), A(P(s)), A(P(s, (grande ? 3 : 1.5) * Math.Max(1, 2 / _s))));
            if (Math.Abs(s % (_s >= 2 ? 10 : 20)) < 1e-6)
                ctx.DrawText(Txt($"{s:0}", 9), A(P(s, -1)) + new Point(2, 0));
        }
        if (o != null && o.S.Length > 1)
        {
            double imax = Math.Max(1e-12, o.I.Max());
            const double alto = 18;
            var g = new StreamGeometry();
            using (var gc = g.Open())
            {
                gc.BeginFigure(A(P(o.S[0])), true);
                for (int i = 0; i < o.S.Length; ++i) gc.LineTo(A(P(o.S[i], alto * o.I[i] / imax)));
                gc.LineTo(A(P(o.S[^1])));
                gc.EndFigure(true);
            }
            ctx.DrawGeometry(new SolidColorBrush(Color.FromArgb(90, 230, 30, 30)), new Pen(new SolidColorBrush(Color.FromRgb(220, 30, 30)), 1), g);
            if (!double.IsNaN(o.Borde))
            {
                ctx.DrawLine(new Pen(tinta, 2, new DashStyle(new double[] { 3, 2 }, 0)), A(P(o.Borde, -3)), A(P(o.Borde, alto + 4)));
                ctx.DrawText(Txt(o.Instrumento ? $"borde: píxel {o.BordePx:0}" : $"borde {o.Borde:0.0} mm", 11), A(P(o.Borde, alto + 6)) + new Point(4, -6));
            }
        }
    }
}
