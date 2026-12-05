using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Media;

namespace ORTMk.Vistas;

public sealed record Serie(string Nombre, Color Color, double[] X, double[] Y, bool Discontinua = false);

/// <summary>Gráfica de líneas sencilla con ejes, leyenda, cursor vertical y lectura bajo el puntero.</summary>
public sealed class Grafica : Control
{
    public static readonly StyledProperty<IReadOnlyList<Serie>?> SeriesProperty = AvaloniaProperty.Register<Grafica, IReadOnlyList<Serie>?>(nameof(Series));
    public static readonly StyledProperty<string> TituloProperty = AvaloniaProperty.Register<Grafica, string>(nameof(Titulo), "");
    public static readonly StyledProperty<string> EjeXProperty = AvaloniaProperty.Register<Grafica, string>(nameof(EjeX), "");
    public static readonly StyledProperty<string> EjeYProperty = AvaloniaProperty.Register<Grafica, string>(nameof(EjeY), "");
    public static readonly StyledProperty<double> MarcaXProperty = AvaloniaProperty.Register<Grafica, double>(nameof(MarcaX), double.NaN);

    public IReadOnlyList<Serie>? Series { get => GetValue(SeriesProperty); set => SetValue(SeriesProperty, value); }
    public string Titulo { get => GetValue(TituloProperty); set => SetValue(TituloProperty, value); }
    public string EjeX { get => GetValue(EjeXProperty); set => SetValue(EjeXProperty, value); }
    public string EjeY { get => GetValue(EjeYProperty); set => SetValue(EjeYProperty, value); }
    public double MarcaX { get => GetValue(MarcaXProperty); set => SetValue(MarcaXProperty, value); }
    public static readonly StyledProperty<bool> RobustaProperty = AvaloniaProperty.Register<Grafica, bool>(nameof(Robusta));
    /// <summary>Escala vertical por percentiles (1–99 %): los picos breves se salen por arriba o por abajo.</summary>
    public bool Robusta { get => GetValue(RobustaProperty); set => SetValue(RobustaProperty, value); }

    static Grafica() => AffectsRender<Grafica>(SeriesProperty, TituloProperty, EjeXProperty, EjeYProperty, MarcaXProperty, RobustaProperty);

    public Grafica()
    {
        ClipToBounds = true;
        MinHeight = 140;
        ActualThemeVariantChanged += (_, _) => InvalidateVisual();
    }

    private Point? _raton;

    protected override void OnPointerMoved(PointerEventArgs e)
    {
        _raton = e.GetPosition(this);
        InvalidateVisual();
    }

    protected override void OnPointerExited(PointerEventArgs e)
    {
        _raton = null;
        InvalidateVisual();
    }

    private static FormattedText Txt(string s, double size, IBrush b) =>
        new(s, CultureInfo.CurrentCulture, FlowDirection.LeftToRight, Typeface.Default, size, b);

    private static double[] Marcas(double lo, double hi, int n)
    {
        double paso = Math.Pow(10, Math.Floor(Math.Log10((hi - lo) / n)));
        foreach (var m in new[] { 1.0, 2, 2.5, 5, 10 })
            if ((hi - lo) / (paso * m) <= n)
            {
                paso *= m;
                break;
            }
        var r = new List<double>();
        for (double v = Math.Ceiling(lo / paso) * paso; v <= hi + paso * 1e-9; v += paso) r.Add(Math.Abs(v) < paso * 1e-9 ? 0 : v);
        return r.ToArray();
    }

    private static string Num(double v, double rango)
    {
        double a = Math.Abs(rango);
        if (a == 0 || double.IsNaN(a)) return v.ToString("G4");
        if (a < 1e-3 || Math.Abs(v) >= 1e5) return v.ToString("0.0#E+0");
        int dec = Math.Clamp((int)Math.Ceiling(-Math.Log10(a)) + 1, 0, 6);
        return v.ToString("F" + dec);
    }

    public override void Render(DrawingContext ctx)
    {
        var fondo = new SolidColorBrush(Estilo.FondoGrafica(this));
        var tinta = new SolidColorBrush(Estilo.Tinta(this));
        var rejilla = new Pen(new SolidColorBrush(Estilo.Rejilla(this)), 1);
        ctx.FillRectangle(fondo, new Rect(Bounds.Size));
        ctx.DrawRectangle(null, new Pen(new SolidColorBrush(Estilo.Marco(this)), 1), new Rect(Bounds.Size).Deflate(0.5));
        if (Titulo.Length > 0) ctx.DrawText(Txt(Titulo, 12, tinta), new Point(10, 4));
        var series = Series?.Where(s => s.X.Length > 0 && s.X.Length == s.Y.Length).ToList();
        if (series == null || series.Count == 0) return;

        double x0 = double.PositiveInfinity, x1 = double.NegativeInfinity, y0 = double.PositiveInfinity, y1 = double.NegativeInfinity;
        foreach (var s in series)
            for (int i = 0; i < s.X.Length; ++i)
            {
                if (!double.IsFinite(s.X[i]) || !double.IsFinite(s.Y[i])) continue;
                x0 = Math.Min(x0, s.X[i]);
                x1 = Math.Max(x1, s.X[i]);
                y0 = Math.Min(y0, s.Y[i]);
                y1 = Math.Max(y1, s.Y[i]);
            }
        if (!double.IsFinite(x0)) return;
        if (Robusta)
        {
            var todos = series.SelectMany(s => s.Y.Where(double.IsFinite)).OrderBy(v => v).ToArray();
            if (todos.Length > 20)
            {
                y0 = Math.Min(todos[(int)(0.01 * (todos.Length - 1))], 0);
                y1 = Math.Max(todos[(int)(0.99 * (todos.Length - 1))], 0);
            }
        }
        if (x1 <= x0) x1 = x0 + 1;
        if (y1 - y0 < 1e-12 * Math.Max(1, Math.Abs(y0))) (y0, y1) = (y0 - 0.5 * Math.Max(1e-6, Math.Abs(y0) * 1e-3), y1 + 0.5 * Math.Max(1e-6, Math.Abs(y1) * 1e-3));
        double pad = (y1 - y0) * 0.06;
        y0 -= pad;
        y1 += pad;

        double L = 62, R = 12, B = 38;
        // Leyenda encima del área de trazado.
        var leyenda = new List<(Serie s, FormattedText tx, Point p)>();
        {
            double lx = L, ly = 22;
            foreach (var s in series)
            {
                var tx = Txt(s.Nombre, 10, tinta);
                if (lx + tx.Width + 24 > Bounds.Width - R && lx > L)
                {
                    lx = L;
                    ly += 14;
                }
                leyenda.Add((s, tx, new Point(lx, ly)));
                lx += tx.Width + 32;
            }
        }
        double T = (leyenda.Count > 0 ? leyenda[^1].p.Y : 8) + 18;
        double ancho = Math.Max(10, Bounds.Width - L - R), alto = Math.Max(10, Bounds.Height - T - B);
        Point P(double x, double y) => new(L + (x - x0) / (x1 - x0) * ancho, T + (1 - (y - y0) / (y1 - y0)) * alto);

        foreach (var v in Marcas(x0, x1, Math.Max(2, (int)(ancho / 80))))
        {
            var p = P(v, y0);
            ctx.DrawLine(rejilla, new Point(p.X, T), new Point(p.X, T + alto));
            var tx = Txt(Num(v, x1 - x0), 10, tinta);
            ctx.DrawText(tx, new Point(p.X - tx.Width / 2, T + alto + 3));
        }
        foreach (var v in Marcas(y0, y1, Math.Max(2, (int)(alto / 34))))
        {
            var p = P(x0, v);
            ctx.DrawLine(rejilla, new Point(L, p.Y), new Point(L + ancho, p.Y));
            var tx = Txt(Num(v, y1 - y0), 10, tinta);
            ctx.DrawText(tx, new Point(L - tx.Width - 4, p.Y - 7));
        }
        ctx.DrawRectangle(null, new Pen(tinta, 1), new Rect(L, T, ancho, alto));
        if (EjeX.Length > 0)
        {
            var tx = Txt(EjeX, 10, tinta);
            ctx.DrawText(tx, new Point(L + ancho - tx.Width, T + alto + 18));
        }
        if (EjeY.Length > 0)
            using (ctx.PushTransform(Matrix.CreateRotation(-Math.PI / 2) * Matrix.CreateTranslation(4, T + alto)))
                ctx.DrawText(Txt(EjeY, 10, tinta), new Point(0, 0));

        using (ctx.PushClip(new Rect(L, T, ancho, alto)))
        {
            foreach (var s in series)
            {
                var g = new StreamGeometry();
                using (var gc = g.Open())
                {
                    bool abierto = false;
                    for (int i = 0; i < s.X.Length; ++i)
                    {
                        if (!double.IsFinite(s.Y[i]) || !double.IsFinite(s.X[i]))
                        {
                            if (abierto) gc.EndFigure(false);
                            abierto = false;
                            continue;
                        }
                        if (!abierto)
                        {
                            gc.BeginFigure(P(s.X[i], s.Y[i]), false);
                            abierto = true;
                        }
                        else gc.LineTo(P(s.X[i], s.Y[i]));
                    }
                    if (abierto) gc.EndFigure(false);
                }
                var pen = new Pen(new SolidColorBrush(s.Color), 1.6, s.Discontinua ? new DashStyle(new double[] { 4, 3 }, 0) : null);
                ctx.DrawGeometry(null, pen, g);
            }
            if (double.IsFinite(MarcaX))
            {
                var p = P(MarcaX, y0);
                ctx.DrawLine(new Pen(new SolidColorBrush(Estilo.ConAlfa(Estilo.Tinta(this), 0.65)), 1, new DashStyle(new double[] { 3, 3 }, 0)),
                    new Point(p.X, T), new Point(p.X, T + alto));
            }
        }

        // Leyenda.
        foreach (var (se, tx, p) in leyenda)
        {
            ctx.DrawLine(new Pen(new SolidColorBrush(se.Color), 2.5, se.Discontinua ? new DashStyle(new double[] { 3, 2 }, 0) : null),
                new Point(p.X, p.Y + 7), new Point(p.X + 16, p.Y + 7));
            ctx.DrawText(tx, new Point(p.X + 20, p.Y));
        }

        // Lectura bajo el puntero.
        if (_raton is { } m && m.X >= L && m.X <= L + ancho && m.Y >= T && m.Y <= T + alto)
        {
            double xm = x0 + (m.X - L) / ancho * (x1 - x0);
            ctx.DrawLine(new Pen(new SolidColorBrush(Color.FromArgb(90, 0, 0, 200)), 1), new Point(m.X, T), new Point(m.X, T + alto));
            var lineas = new List<string> { $"{EjeX.Split(' ')[0]} = {Num(xm, x1 - x0)}" };
            foreach (var s in series)
            {
                int k = 0;
                double best = double.PositiveInfinity;
                for (int i = 0; i < s.X.Length; ++i)
                    if (Math.Abs(s.X[i] - xm) < best)
                    {
                        best = Math.Abs(s.X[i] - xm);
                        k = i;
                    }
                lineas.Add($"{s.Nombre}: {Num(s.Y[k], y1 - y0)}");
            }
            var tx = Txt(string.Join("\n", lineas), 10, tinta);
            double bx = m.X + 10 + tx.Width > L + ancho ? m.X - tx.Width - 14 : m.X + 10;
            ctx.FillRectangle(new SolidColorBrush(Estilo.ConAlfa(Estilo.FondoGrafica(this), 0.92)), new Rect(bx - 3, T + 4, tx.Width + 6, tx.Height + 4));
            ctx.DrawText(tx, new Point(bx, T + 6));
        }
    }
}
