using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform;
using Avalonia.Styling;
using ORTMk.Modelos;

namespace ORTMk.Vistas;

/// <summary>Colores de los controles dibujados a mano, según el tema (claro u oscuro).</summary>
public static class Estilo
{
    public static bool Oscuro(Control c) => c.ActualThemeVariant == ThemeVariant.Dark;
    public static Color Fondo(Control c) => Oscuro(c) ? Color.FromRgb(30, 33, 38) : Color.FromRgb(250, 250, 252);
    public static Color FondoGrafica(Control c) => Oscuro(c) ? Color.FromRgb(36, 39, 45) : Colors.White;
    public static Color Tinta(Control c) => Oscuro(c) ? Color.FromRgb(214, 218, 224) : Color.FromRgb(40, 40, 50);
    public static Color Rejilla(Control c) => Oscuro(c) ? Color.FromRgb(58, 62, 70) : Color.FromRgb(230, 230, 236);
    public static Color Marco(Control c) => Oscuro(c) ? Color.FromRgb(80, 84, 92) : Color.FromRgb(210, 210, 218);
    public static Color Contorno(Control c) => Oscuro(c) ? Color.FromRgb(200, 205, 212) : Color.FromRgb(40, 40, 50);
    public static Color Aristas(Control c) => Oscuro(c) ? Color.FromArgb(150, 225, 230, 238) : Color.FromArgb(150, 25, 25, 35);
    /// <summary>Color del haz: el de su longitud de onda (650 nm rojo, 589 nm ámbar). Los rayos que llegan a la
    /// pantalla o al sensor van con el color pleno; los demás (los que entran en la muestra), más claros.</summary>
    public static Color Haz(bool pantalla, double nm)
    {
        var c = Espectro(double.IsNaN(nm) || nm <= 0 ? 650 : nm);
        return pantalla ? c : Mezcla(c, Colors.White, 0.4);
    }

    public static Color Haz(Abanico.Tramo t) => Haz(t.Pantalla, t.Nm);

    /// <summary>Color aproximado de una longitud de onda visible (380–780 nm), con la intensidad reducida en los
    /// extremos, donde el ojo es poco sensible. Algoritmo de Dan Bruton (gamma 0,8).</summary>
    public static Color Espectro(double nm)
    {
        double r, g, b;
        if (nm < 440) (r, g, b) = (-(nm - 440) / 60.0, 0, 1);
        else if (nm < 490) (r, g, b) = (0, (nm - 440) / 50.0, 1);
        else if (nm < 510) (r, g, b) = (0, 1, -(nm - 510) / 20.0);
        else if (nm < 580) (r, g, b) = ((nm - 510) / 70.0, 1, 0);
        else if (nm < 645) (r, g, b) = (1, -(nm - 645) / 65.0, 0);
        else (r, g, b) = (1, 0, 0);
        double f = nm < 420 ? 0.3 + 0.7 * (nm - 380) / 40.0 : nm > 700 ? 0.3 + 0.7 * (780 - nm) / 80.0 : 1.0;
        byte C(double x) => (byte)Math.Round(255 * Math.Pow(Math.Clamp(x * Math.Clamp(f, 0.3, 1), 0, 1), 0.8));
        return Color.FromRgb(C(r), C(g), C(b));
    }

    public static Color Mezcla(Color a, Color b, double t) => Color.FromRgb(
        (byte)(a.R + t * (b.R - a.R)), (byte)(a.G + t * (b.G - a.G)), (byte)(a.B + t * (b.B - a.B)));

    public static Color ConAlfa(Color c, double a) => Color.FromArgb((byte)Math.Clamp(255 * a, 0, 255), c.R, c.G, c.B);
}

/// <summary>
/// Abanico láser como superficie continua: une cada par de rayos vecinos que siguen el mismo camino con un
/// cuadrilátero semitransparente cuya opacidad sigue a la potencia (perfil gaussiano del haz).
/// </summary>
public static class Abanico
{
    public readonly record struct Tramo(Point A, Point B, Point C, Point D, double Opacidad, bool Pantalla, double Nm);

    public static List<Tramo> Tramos(ResultadoOptico o, double opacidadMax = 0.45)
    {
        var r = new List<Tramo>();
        if (o.Rayos.Count < 2) return r;
        double pmax = Math.Max(1e-12, o.Rayos.Max(x => x.Potencia));
        for (int i = 0; i + 1 < o.Rayos.Count; ++i)
        {
            var a = o.Rayos[i];
            var b = o.Rayos[i + 1];
            if (a.Estado != b.Estado || a.Puntos.Length != b.Puntos.Length) continue;
            double p = 0.5 * (a.Potencia + b.Potencia) / pmax;
            double op = opacidadMax * Math.Sqrt(Math.Clamp(p, 0, 1));
            if (op < 0.01) continue;
            bool pant = a.Estado == "pantalla";
            if (!pant) op *= 0.5;
            for (int k = 0; k + 1 < a.Puntos.Length; ++k)
                r.Add(new Tramo(a.Puntos[k], a.Puntos[k + 1], b.Puntos[k + 1], b.Puntos[k], op, pant, o.LongitudOnda));
        }
        return r;
    }
}

public enum Campo { Temperatura, Incremento, Flujo }

/// <summary>Mapa del campo térmico de una instantánea en un bitmap (una celda = un píxel).</summary>
public sealed class GeneradorMapa
{
    private WriteableBitmap? _bitmap;
    private (double min, double max)? _rango;
    private (ResultadoTermico?, int, Campo, string) _clave;
    private (ResultadoTermico?, Campo, string, int) _claveRango;

    public (double min, double max, string unidad, bool divergente) RangoActual { get; private set; }

    /// <summary>Densidad de flujo de calor |q| = k|∇T| (W/m²), con diferencias dentro de la misma pieza.</summary>
    public static double FlujoEn(ResultadoTermico t, float[] f, int i, int j)
    {
        int c = j * t.Nx + i, p = t.Celda[c];
        if (p < 0) return double.NaN;
        double h = t.Dx * 1e-3;
        double Der(int c1, int c2, bool ok1, bool ok2)
        {
            bool a = ok1 && t.Celda[c1] == p, b = ok2 && t.Celda[c2] == p;
            if (a && b) return (f[c2] - f[c1]) / (2 * h);
            if (b) return (f[c2] - f[c]) / h;
            if (a) return (f[c] - f[c1]) / h;
            return 0;
        }
        double gx = Der(c - 1, c + 1, i > 0, i < t.Nx - 1);
        double gz = Der(c - t.Nx, c + t.Nx, j > 0, j < t.Nz - 1);
        return t.Piezas[p].K * Math.Sqrt(gx * gx + gz * gz);
    }

    private (double, double) Rango(ResultadoTermico t, int inst, Campo campo, string capa)
    {
        var clave = (t, campo, capa, campo == Campo.Flujo ? inst : -1);
        if (_rango is { } r && _claveRango == clave) return r;
        bool Visible(int c) => t.Celda[c] >= 0 && (capa.Length == 0 || t.Piezas[t.Celda[c]].Rol == capa);
        double lo = double.PositiveInfinity, hi = double.NegativeInfinity;
        var f0 = t.Instantaneas[0];
        // Temperatura y ΔT: escala fija en toda la simulación (la animación es comparable); |q|: la del instante.
        var cuales = campo == Campo.Flujo ? new[] { t.Instantaneas[inst] } : t.Instantaneas.ToArray();
        foreach (var f in cuales)
            for (int j = 0; j < t.Nz; ++j)
                for (int i = 0; i < t.Nx; ++i)
                {
                    int c = j * t.Nx + i;
                    if (!Visible(c)) continue;
                    double v = campo switch { Campo.Temperatura => f[c], Campo.Incremento => f[c] - f0[c], _ => FlujoEn(t, f, i, j) };
                    if (double.IsNaN(v)) continue;
                    lo = Math.Min(lo, v);
                    hi = Math.Max(hi, v);
                }
        if (campo == Campo.Incremento) (lo, hi) = (-Math.Max(Math.Abs(lo), Math.Abs(hi)), Math.Max(Math.Abs(lo), Math.Abs(hi)));
        if (campo == Campo.Flujo) lo = 0;
        if (!(hi > lo)) hi = lo + 1e-3;
        _rango = (lo, hi);
        _claveRango = clave;
        return (lo, hi);
    }

    /// <summary>Bitmap con la fila 0 arriba (z máxima). Las celdas de otras capas salen en gris translúcido.</summary>
    public WriteableBitmap Generar(ResultadoTermico t, int inst, Campo campo, string capa)
    {
        inst = Math.Clamp(inst, 0, t.Instantaneas.Count - 1);
        if (_bitmap != null && _clave == (t, inst, campo, capa)) return _bitmap;
        _clave = (t, inst, campo, capa);
        if (_bitmap == null || _bitmap.PixelSize.Width != t.Nx || _bitmap.PixelSize.Height != t.Nz)
        {
            _bitmap?.Dispose();
            _bitmap = new WriteableBitmap(new PixelSize(t.Nx, t.Nz), new Vector(96, 96), PixelFormat.Bgra8888, AlphaFormat.Premul);
        }
        var f = t.Instantaneas[inst];
        var f0 = t.Instantaneas[0];
        var (lo, hi) = Rango(t, inst, campo, capa);
        RangoActual = (lo, hi, campo switch { Campo.Temperatura => "°C", Campo.Incremento => "K", _ => "W/m²" }, campo == Campo.Incremento);
        var fila = new int[t.Nx];
        using var fb = _bitmap.Lock();
        for (int r = 0; r < t.Nz; ++r)
        {
            int j = t.Nz - 1 - r;
            for (int i = 0; i < t.Nx; ++i)
            {
                int c = j * t.Nx + i, p = t.Celda[c];
                if (p < 0)
                {
                    fila[i] = 0;
                    continue;
                }
                Color col;
                if (capa.Length > 0 && t.Piezas[p].Rol != capa) col = Color.FromArgb(70, 160, 160, 160);
                else if (campo == Campo.Incremento) col = Paleta.Divergente((f[c] - f0[c]) / hi);
                else col = Paleta.En(((campo == Campo.Temperatura ? f[c] : FlujoEn(t, f, i, j)) - lo) / (hi - lo));
                int a = col.A;
                fila[i] = (a << 24) | ((col.R * a / 255) << 16) | ((col.G * a / 255) << 8) | (col.B * a / 255);
            }
            Marshal.Copy(fila, 0, fb.Address + r * fb.RowBytes, t.Nx);
        }
        return _bitmap;
    }

    /// <summary>Barra de colores con la escala, en la esquina superior derecha del control.</summary>
    public void DibujarEscala(DrawingContext ctx, Control c, Rect limites)
    {
        var (lo, hi, unidad, div) = RangoActual;
        var tinta = new SolidColorBrush(Estilo.Tinta(c));
        double x = limites.Right - 52, y0 = limites.Top + 16, h = Math.Min(220, limites.Height - 60);
        for (int k = 0; k < 100; ++k)
        {
            double f = 1 - k / 99.0;
            var col = div ? Paleta.Divergente(2 * f - 1) : Paleta.En(f);
            ctx.FillRectangle(new SolidColorBrush(col), new Rect(x, y0 + h * k / 100.0, 14, h / 100.0 + 1));
        }
        ctx.DrawRectangle(null, new Pen(tinta, 1), new Rect(x, y0, 14, h));
        string F(double v) => Math.Abs(hi - lo) < 1 ? v.ToString("0.000") : (Math.Abs(hi - lo) < 20 ? v.ToString("0.00") : v.ToString("0"));
        FormattedText T(string s) => new(s, System.Globalization.CultureInfo.CurrentCulture, FlowDirection.LeftToRight, Typeface.Default, 10, tinta);
        ctx.DrawText(T(F(hi)), new Point(x - 4, y0 - 14));
        ctx.DrawText(T(F((hi + lo) / 2)), new Point(x + 16, y0 + h / 2 - 7));
        ctx.DrawText(T(F(lo)), new Point(x - 4, y0 + h + 1));
        ctx.DrawText(T(unidad), new Point(x, y0 + h + 14));
    }
}
