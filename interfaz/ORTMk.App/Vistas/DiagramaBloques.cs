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
/// Diagrama de bloques de la electrónica: un rectángulo por componente (en la posición x, y de
/// electronica.json) y una flecha por conexión, del color de su cable. Al pulsar un bloque se
/// selecciona; las conexiones del bloque seleccionado (o la conexión seleccionada) se resaltan.
/// </summary>
public sealed class DiagramaBloques : Control
{
    public static readonly StyledProperty<Electronica?> ElectronicaProperty =
        AvaloniaProperty.Register<DiagramaBloques, Electronica?>(nameof(Electronica));
    public static readonly StyledProperty<ComponenteElectronico?> ComponenteProperty =
        AvaloniaProperty.Register<DiagramaBloques, ComponenteElectronico?>(nameof(Componente), defaultBindingMode: Avalonia.Data.BindingMode.TwoWay);
    public static readonly StyledProperty<ConexionElectronica?> ConexionProperty =
        AvaloniaProperty.Register<DiagramaBloques, ConexionElectronica?>(nameof(Conexion));

    public Electronica? Electronica { get => GetValue(ElectronicaProperty); set => SetValue(ElectronicaProperty, value); }
    public ComponenteElectronico? Componente { get => GetValue(ComponenteProperty); set => SetValue(ComponenteProperty, value); }
    public ConexionElectronica? Conexion { get => GetValue(ConexionProperty); set => SetValue(ConexionProperty, value); }

    static DiagramaBloques()
    {
        AffectsRender<DiagramaBloques>(ElectronicaProperty, ComponenteProperty, ConexionProperty);
    }

    // Las cajas se ajustan al nombre (hasta 3 líneas de 200 px); la rejilla se reparte con el tamaño máximo.
    private const double AnchoMin = 150, AnchoMax = 200, AltoMin = 40;
    private double AnchoBloque = AnchoMin, AltoBloque = AltoMin;
    private readonly List<(Rect r, ComponenteElectronico c)> _cajas = new();

    private Point Centro(ComponenteElectronico c)
    {
        double m = 16;
        double w = Math.Max(1, Bounds.Width - 2 * m - AnchoBloque), h = Math.Max(1, Bounds.Height - 2 * m - AltoBloque);
        return new Point(m + AnchoBloque / 2 + c.X / 100 * w, m + AltoBloque / 2 + c.Y / 100 * h);
    }

    protected override void OnPointerPressed(PointerPressedEventArgs e)
    {
        base.OnPointerPressed(e);
        var q = e.GetPosition(this);
        foreach (var (r, c) in _cajas)
            if (r.Contains(q))
            {
                Componente = c;
                return;
            }
    }

    /// <summary>Punto del borde del rectángulo r en la dirección de «hacia».</summary>
    private static Point Borde(Rect r, Point hacia)
    {
        var c = r.Center;
        double dx = hacia.X - c.X, dy = hacia.Y - c.Y;
        if (Math.Abs(dx) < 1e-9 && Math.Abs(dy) < 1e-9) return c;
        double tx = Math.Abs(dx) < 1e-9 ? double.MaxValue : r.Width / 2 / Math.Abs(dx);
        double ty = Math.Abs(dy) < 1e-9 ? double.MaxValue : r.Height / 2 / Math.Abs(dy);
        double t = Math.Min(tx, ty);
        return new Point(c.X + dx * t, c.Y + dy * t);
    }

    public override void Render(DrawingContext ctx)
    {
        var e = Electronica;
        var fondo = Estilo.FondoGrafica(this);
        ctx.FillRectangle(new SolidColorBrush(fondo), new Rect(Bounds.Size));
        _cajas.Clear();
        if (e == null) return;
        var tinta = Estilo.Tinta(this);
        FormattedText Nombre(ComponenteElectronico c, bool negrita, double alfa) =>
            new(c.Nombre, CultureInfo.CurrentCulture, FlowDirection.LeftToRight,
                new Typeface(Typeface.Default.FontFamily, FontStyle.Normal, negrita ? FontWeight.Bold : FontWeight.SemiBold), 11.5,
                new SolidColorBrush(Estilo.ConAlfa(tinta, alfa)))
            { MaxTextWidth = AnchoMax - 14, TextAlignment = TextAlignment.Center, MaxLineCount = 3, Trimming = TextTrimming.CharacterEllipsis };
        var tam = e.Componentes.ToDictionary(c => c.Id, c =>
        {
            var ft = Nombre(c, true, 1);
            return new Size(Math.Clamp(ft.WidthIncludingTrailingWhitespace + 18, AnchoMin, AnchoMax), Math.Max(AltoMin, ft.Height + 12));
        });
        AnchoBloque = tam.Values.Max(t => t.Width);
        AltoBloque = tam.Values.Max(t => t.Height);
        var rects = e.Componentes.ToDictionary(c => c.Id, c =>
        {
            var p = Centro(c);
            var t = tam[c.Id];
            return new Rect(p.X - t.Width / 2, p.Y - t.Height / 2, t.Width, t.Height);
        });
        var sel = Componente;
        var con = Conexion;
        bool Activa(ConexionElectronica x) => con != null ? x == con : sel != null && (x.De == sel.Id || x.A == sel.Id);
        bool hayFoco = sel != null || con != null;

        // Flechas (las activas, encima). Si dos conexiones unen los mismos bloques, se separan.
        var pares = new Dictionary<string, int>();
        var etiquetas = new List<(Point m, string texto, Vector normal)>();
        foreach (var x in e.Conexiones.OrderBy(Activa))
        {
            if (!rects.TryGetValue(x.De, out var ra) || !rects.TryGetValue(x.A, out var rb)) continue;
            var clave = string.CompareOrdinal(x.De, x.A) < 0 ? x.De + "|" + x.A : x.A + "|" + x.De;
            int k = pares.TryGetValue(clave, out var kk) ? kk + 1 : 0;
            pares[clave] = k;
            var a0 = Borde(ra, rb.Center);
            var b0 = Borde(rb, ra.Center);
            var d = b0 - a0;
            double len = Math.Max(1e-6, Math.Sqrt(d.X * d.X + d.Y * d.Y));
            var n = new Vector(-d.Y / len, d.X / len) * ((k % 2 == 0 ? 1 : -1) * 6 * ((k + 1) / 2));
            var a = a0 + n;
            var b = b0 + n;
            bool act = Activa(x);
            var col = hayFoco && !act ? Estilo.ConAlfa(x.Color, 0.22) : x.Color;
            var pen = new Pen(new SolidColorBrush(col), act ? 3 : 1.8, x.Tipo == "senal" || x.Tipo == "datos" ? new DashStyle(new double[] { 4, 2 }, 0) : null);
            ctx.DrawLine(pen, a, b);
            var u = (b - a) / Math.Max(1e-6, Math.Sqrt((b - a).X * (b - a).X + (b - a).Y * (b - a).Y));
            var pu = new Vector(-u.Y, u.X);
            var punta = new StreamGeometry();
            using (var g = punta.Open())
            {
                g.BeginFigure(b, true);
                g.LineTo(b - u * 10 + pu * 4.5);
                g.LineTo(b - u * 10 - pu * 4.5);
                g.EndFigure(true);
            }
            ctx.DrawGeometry(new SolidColorBrush(col), null, punta);
            if (act) etiquetas.Add((a + (b - a) * (k % 2 == 0 ? 0.42 : 0.62), x.Senal, pu));  // escalonadas si hay dos cables entre los mismos bloques
        }

        // Bloques.
        foreach (var c in e.Componentes)
        {
            var r = rects[c.Id];
            _cajas.Add((r, c));
            bool esSel = c == sel || (con != null && (con.De == c.Id || con.A == c.Id));
            double alfa = hayFoco && !esSel && !(sel != null && e.Conexiones.Any(x => Activa(x) && (x.De == c.Id || x.A == c.Id))) ? 0.35 : 1.0;
            ctx.DrawRectangle(new SolidColorBrush(Estilo.ConAlfa(c.Color, 0.28 * alfa + 0.05)),
                new Pen(new SolidColorBrush(Estilo.ConAlfa(c.Color, alfa)), esSel ? 3 : 1.5, c.Externo ? new DashStyle(new double[] { 3, 2 }, 0) : null), r, 6, 6);
            var ft = Nombre(c, esSel, Math.Max(0.45, alfa));
            ft.MaxTextWidth = r.Width - 14;
            ctx.DrawText(ft, new Point(r.X + 7, r.Center.Y - ft.Height / 2));
        }

        // Etiquetas de los cables activos, encima de todo. Si una pisa otra etiqueta o una caja, se aparta del cable
        // (a un lado y a otro, cada vez más lejos) hasta encontrar sitio.
        var ocupado = new List<Rect>(rects.Values);
        foreach (var (m, texto, normal) in etiquetas)
        {
            var ft = new FormattedText(texto, CultureInfo.CurrentCulture, FlowDirection.LeftToRight, Typeface.Default, 11, new SolidColorBrush(tinta));
            Rect En(Point p) => new(p.X - ft.Width / 2 - 3, p.Y - ft.Height / 2 - 1, ft.Width + 6, ft.Height + 2);
            var r = En(m);
            for (int i = 1; i <= 12 && ocupado.Any(o => o.Intersects(r)); ++i)
                r = En(m + normal * ((i % 2 == 1 ? 1 : -1) * (ft.Height + 3) * ((i + 1) / 2)));
            ocupado.Add(r);
            ctx.FillRectangle(new SolidColorBrush(Estilo.ConAlfa(fondo, 0.9)), r, 3);
            ctx.DrawText(ft, r.TopLeft + new Vector(3, 1));
        }

        var ley = new FormattedText("— alimentación / potencia   - - señales y datos   (pulse un bloque)", CultureInfo.CurrentCulture,
            FlowDirection.LeftToRight, Typeface.Default, 10.5, new SolidColorBrush(Estilo.ConAlfa(tinta, 0.7)));
        ctx.DrawText(ley, new Point(Bounds.Width - ley.Width - 8, 4));
    }
}
