using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using Avalonia.Media;

namespace ORTMk.Modelos;

/// <summary>Una fila de la comparación: la característica, el valor del modelo y el del refractómetro comercial.</summary>
public sealed class FilaComparacion
{
    public string Caracteristica { get; init; } = "";
    public string Modelo { get; init; } = "";
    public string Referencia { get; init; } = "";
    /// <summary>+1: ventaja del modelo; −1: desventaja; 0: igualados (o sin dato).</summary>
    public int Veredicto { get; init; }
    public string Nota { get; init; } = "";
    public string TextoVeredicto => Veredicto > 0 ? "ventaja" : Veredicto < 0 ? "desventaja" : "igual";
    /// <summary>Verde si el modelo gana, rojo si pierde y sin color (blanco) si quedan igualados.</summary>
    public IBrush Fondo => Veredicto > 0 ? new SolidColorBrush(Color.FromRgb(0xC8, 0xE6, 0xC9))
        : Veredicto < 0 ? new SolidColorBrush(Color.FromRgb(0xFF, 0xCD, 0xD2)) : Brushes.Transparent;
    /// <summary>Las filas con color llevan texto oscuro (estilo Border.marcada); las demás, el del tema.</summary>
    public bool TintaPropia => Veredicto != 0;
}

/// <summary>Un refractómetro comercial con el que comparar (modelos/comparacion_refractometros.json).</summary>
public sealed class ReferenciaComercial
{
    public string Id = "", Nombre = "", Descripcion = "";
    public Dictionary<string, (double v, string texto)> Valores { get; } = new();
    public override string ToString() => Nombre;
}

/// <summary>Comparación de un modelo casero con refractómetros comerciales.</summary>
public sealed class Comparacion
{
    private sealed record Criterio(string Id, string Nombre, string Mejor, double Tolerancia, string Nota);

    private readonly List<Criterio> _criterios = new();
    private readonly Dictionary<string, (double v, string texto)> _modelo = new();
    public List<ReferenciaComercial> Referencias { get; } = new();
    public List<string> Fuentes { get; } = new();

    private static Dictionary<string, (double, string)> Valores(JsonNode? n, Dictionary<string, (double, string)> d)
    {
        foreach (var (k, x) in n?.AsObject() ?? new JsonObject())
            d[k] = (J.Num(x?["v"]), J.Str(x?["texto"]));
        return d;
    }

    /// <summary>Lee el archivo; null si no existe o el modelo no figura en él.</summary>
    public static Comparacion? Leer(string ruta, string modelo)
    {
        if (!System.IO.File.Exists(ruta)) return null;
        var j = JsonNode.Parse(System.IO.File.ReadAllText(ruta))!;
        var m = j["modelos"]?[modelo];
        if (m == null) return null;
        var c = new Comparacion();
        foreach (var k in j["criterios"]?.AsArray() ?? new JsonArray())
            c._criterios.Add(new Criterio(J.Str(k?["id"]), J.Str(k?["nombre"]), J.Str(k?["mejor"], "nivel"), J.Num(k?["tolerancia"], 0), J.Str(k?["nota"])));
        Valores(m, c._modelo);
        foreach (var r in j["referencias"]?.AsArray() ?? new JsonArray())
        {
            var rc = new ReferenciaComercial { Id = J.Str(r?["id"]), Nombre = J.Str(r?["nombre"]), Descripcion = J.Str(r?["descripcion"]) };
            Valores(r?["valores"], rc.Valores);
            c.Referencias.Add(rc);
        }
        foreach (var f in j["fuentes"]?.AsArray() ?? new JsonArray()) c.Fuentes.Add(J.Str(f));
        return c;
    }

    /// <summary>+1 si el modelo (a) es mejor que la referencia (b), −1 si es peor y 0 si quedan igualados.</summary>
    public static int Comparar(string mejor, double tolerancia, double a, double b)
    {
        if (double.IsNaN(a) || double.IsNaN(b)) return 0;
        if (mejor == "nivel") return Math.Sign(Math.Round(a) - Math.Round(b));
        double escala = Math.Max(Math.Abs(a), Math.Abs(b));
        if (escala == 0 || Math.Abs(a - b) / escala <= tolerancia + 1e-12) return 0;
        return mejor == "menor" ? Math.Sign(b - a) : Math.Sign(a - b);
    }

    public List<FilaComparacion> Filas(ReferenciaComercial r) =>
        _criterios.Where(k => _modelo.ContainsKey(k.Id) && r.Valores.ContainsKey(k.Id)).Select(k =>
        {
            var (a, ta) = _modelo[k.Id];
            var (b, tb) = r.Valores[k.Id];
            return new FilaComparacion { Caracteristica = k.Nombre, Modelo = ta, Referencia = tb, Veredicto = Comparar(k.Mejor, k.Tolerancia, a, b), Nota = k.Nota };
        }).ToList();
}
