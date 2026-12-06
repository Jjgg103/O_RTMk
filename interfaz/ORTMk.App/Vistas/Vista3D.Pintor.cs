using System;
using System.Collections.Generic;
using Avalonia;
using Avalonia.Media;
using ORTMk.Modelos;

namespace ORTMk.Vistas;

/// <summary>
/// Dibujo de reserva sin OpenGL: algoritmo del pintor (caras ordenadas por profundidad, de atrás adelante) con
/// sombreado difuso y transparencias. Más lento que la tarjeta: solo se usa si no hay OpenGL o con ORTMK_3D=pintor.
/// </summary>
public sealed partial class Vista3D
{
    private sealed record Cara(int Solido, V3[] P, V3 N);
    private List<Cara>? _caras;
    private List<(int solido, V3 a, V3 b)> _segmentos = new();
    private readonly Dictionary<uint, (SolidColorBrush brush, Pen pen)> _pinceles = new();

    private void PrepararCaras()
    {
        _caras = new();
        _segmentos = new();
        var d = Diseno;
        if (d == null) return;
        for (int si = 0; si < d.Solidos.Count; ++si)
        {
            var s = d.Solidos[si];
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
    }

    private static IEnumerable<V3[]> Subdividir(V3[] t, double maxLado, int nivel)
    {
        double l0 = (t[1] - t[0]).Norma, l1 = (t[2] - t[1]).Norma, l2 = (t[0] - t[2]).Norma;
        if (Math.Max(l0, Math.Max(l1, l2)) <= maxLado || nivel > 14)
        {
            yield return t;
            yield break;
        }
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

    private static StreamGeometry Geo(IReadOnlyList<Point> pts)
    {
        var g = new StreamGeometry();
        using var gc = g.Open();
        gc.BeginFigure(pts[0], true);
        for (int i = 1; i < pts.Count; ++i) gc.LineTo(pts[i]);
        gc.EndFigure(true);
        return g;
    }

    private (SolidColorBrush brush, Pen pen) Pincel(Color c)
    {
        uint clave = c.ToUInt32();
        if (!_pinceles.TryGetValue(clave, out var p))
        {
            var b = new SolidColorBrush(c);
            p = (b, new Pen(b, 1.0));
            if (_pinceles.Count > 4096) _pinceles.Clear();
            _pinceles[clave] = p;
        }
        return p;
    }

    private void RenderPintor(DrawingContext ctx)
    {
        var d = Diseno;
        if (d == null || d.Solidos.Count == 0) return;
        if (_caras == null) PrepararCaras();
        Base();
        var luz = Luz();
        var apar = new (Color c, double a)[d.Solidos.Count];
        for (int i = 0; i < apar.Length; ++i) apar[i] = Apariencia(d.Solidos[i]);

        // Elementos: 0 = cara, 1 = tramo del abanico, 2 = plano térmico.
        var items = new List<(double z, int tipo, int idx, Point[] pts)>(_caras!.Count + 2000);
        for (int i = 0; i < _caras.Count; ++i)
        {
            var c = _caras[i];
            // Caras traseras de piezas opacas: ni se proyectan.
            if (apar[c.Solido].a > 0.9 && c.N.Dot(_f) > 0.05) continue;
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
                var w = new[] { Proy(new V3(t.A.X, 0, t.A.Y)), Proy(new V3(t.B.X, 0, t.B.Y)), Proy(new V3(t.C.X, 0, t.C.Y)), Proy(new V3(t.D.X, 0, t.D.Y)) };
                items.Add(((w[0].z + w[1].z + w[2].z + w[3].z) / 4 - 0.01, 1, i, new[] { w[0].p, w[1].p, w[2].p, w[3].p }));
            }
        }
        var term = Termico;
        if (term != null && term.Instantaneas.Count > 0)
        {
            double xc = term.X0 + term.Nx * term.Dx / 2, zc = term.Z0 + term.Nz * term.Dx / 2;
            items.Add((Proy(new V3(xc, 0, zc)).z - 0.02, 2, 0, Array.Empty<Point>()));
        }
        items.Sort((a, b) => b.z.CompareTo(a.z));

        foreach (var it in items)
        {
            if (it.tipo == 0)
            {
                var c = _caras[it.idx];
                var (baseC, a) = apar[c.Solido];
                double sh = 0.42 + 0.58 * Math.Abs(c.N.Dot(luz));
                var col = Color.FromArgb((byte)(255 * a), (byte)Math.Min(255, baseC.R * sh), (byte)Math.Min(255, baseC.G * sh),
                    (byte)Math.Min(255, baseC.B * sh));
                var (brush, pen) = Pincel(col);
                // Un trazo del mismo color tapa las rendijas de antialiasing entre triángulos opacos.
                ctx.DrawGeometry(brush, a > 0.9 ? pen : null, Geo(it.pts));
            }
            else if (it.tipo == 1 && tramos != null)
            {
                var t = tramos[it.idx];
                ctx.DrawGeometry(Pincel(Estilo.ConAlfa(Estilo.Haz(t.Pantalla), t.Opacidad)).brush, null, Geo(it.pts));
            }
            else if (it.tipo == 2 && term != null)
            {
                var bmp = Mapa.Generar(term, Instantanea, Campo, Capa);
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

        var arista = Estilo.Aristas(this);
        var penSi = new Pen(new SolidColorBrush(arista), 0.8);
        var penNo = new Pen(new SolidColorBrush(Estilo.ConAlfa(arista, arista.A / 255.0 * 0.25)), 0.6);
        foreach (var (si, a, b) in _segmentos)
            ctx.DrawLine(Resaltada(d.Solidos[si]) ? penSi : penNo, Proy(a).p, Proy(b).p);
    }
}
