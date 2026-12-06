using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;

namespace ORTMk.Modelos;

/// <summary>Un bloque de la electrónica (electronica.json): qué es, qué hace y dónde va.</summary>
public sealed class ComponenteElectronico
{
    public string Id = "", Nombre = "", QueHace = "", PorQue = "", Donde = "", Alimentacion = "";
    public List<string> Grupos { get; } = new();   // grupos del CAD que forman el componente
    public List<string> Pines { get; } = new();
    public double X, Y;                            // posición en el diagrama (0–100)
    public Avalonia.Media.Color Color;
    public bool Externo;
    public override string ToString() => Nombre;
}

/// <summary>Una conexión entre dos bloques; en el CAD es el sólido «Cable_NN».</summary>
public sealed class ConexionElectronica
{
    public int Numero;
    public string De = "", A = "", Senal = "", Tipo = "", Explicacion = "";
    public string NombreDe = "", NombreA = "";
    public Avalonia.Media.Color Color;
    public string Cable => $"Cable_{Numero:00}";
    public override string ToString() => $"{Numero}. {Senal}: {NombreDe} → {NombreA}";
}

public sealed class Electronica
{
    public string Resumen = "";
    public List<string> Cadena { get; } = new();
    public List<ComponenteElectronico> Componentes { get; } = new();
    public List<ConexionElectronica> Conexiones { get; } = new();

    public ComponenteElectronico? Buscar(string id) => Componentes.FirstOrDefault(c => c.Id == id);

    public static Electronica? Leer(string archivo)
    {
        if (!System.IO.File.Exists(archivo)) return null;
        var j = JsonNode.Parse(System.IO.File.ReadAllText(archivo))!;
        var e = new Electronica { Resumen = J.Str(j["resumen"]) };
        foreach (var c in j["cadena"]?.AsArray() ?? new JsonArray()) e.Cadena.Add(J.Str(c));
        void Leer(JsonArray? lista, bool externo)
        {
            foreach (var c in lista ?? new JsonArray())
            {
                var k = new ComponenteElectronico
                {
                    Id = J.Str(c!["id"]), Nombre = J.Str(c["nombre"]), QueHace = J.Str(c["que_hace"]), PorQue = J.Str(c["por_que"]),
                    Donde = J.Str(c["donde"]), Alimentacion = J.Str(c["alimentacion"]), X = J.Num(c["x"], 50), Y = J.Num(c["y"], 50),
                    Color = Avalonia.Media.Color.TryParse(J.Str(c["color"], "#888888"), out var col) ? col : Avalonia.Media.Colors.Gray,
                    Externo = externo,
                };
                if (c["grupos"] is JsonArray gs) k.Grupos.AddRange(gs.Select(g => J.Str(g)));
                else if (!string.IsNullOrEmpty(J.Str(c["grupo"]))) k.Grupos.Add(J.Str(c["grupo"]));
                foreach (var p in c["pines"]?.AsArray() ?? new JsonArray()) k.Pines.Add(J.Str(p));
                e.Componentes.Add(k);
            }
        }
        Leer(j["componentes"]?.AsArray(), false);
        Leer(j["externos"]?.AsArray(), true);
        int n = 0;
        foreach (var c in j["conexiones"]?.AsArray() ?? new JsonArray())
        {
            var x = new ConexionElectronica
            {
                Numero = ++n, De = J.Str(c!["de"]), A = J.Str(c["a"]), Senal = J.Str(c["senal"]), Tipo = J.Str(c["tipo"]),
                Explicacion = J.Str(c["explicacion"]),
                Color = Avalonia.Media.Color.TryParse(J.Str(c["color"], "#888888"), out var col) ? col : Avalonia.Media.Colors.Gray,
            };
            x.NombreDe = e.Buscar(x.De)?.Nombre ?? x.De;
            x.NombreA = e.Buscar(x.A)?.Nombre ?? x.A;
            e.Conexiones.Add(x);
        }
        return e;
    }
}

/// <summary>Partida de la lista de materiales (costes.json).</summary>
public sealed record PartidaCoste(string Grupo, string Pieza, string Especificacion, double Cantidad, double Min, double Max,
    string Variante, string Proveedor, double EurCop = 0)
{
    public string Subtotal => Math.Abs(Min - Max) < 1e-9 ? $"{Cantidad * Min:0.##} €" : $"{Cantidad * Min:0.##}–{Cantidad * Max:0.##} €";
    /// <summary>Subtotal en pesos colombianos (conversión directa, redondeada a miles).</summary>
    public string SubtotalCop => EurCop <= 0 ? "—"
        : Math.Abs(Min - Max) < 1e-9 ? CostesModelo.Cop(Cantidad * Min * EurCop)
        : $"{CostesModelo.Cop(Cantidad * Min * EurCop)}–{CostesModelo.Cop(Cantidad * Max * EurCop)}";
    public string Ud => $"{Cantidad:0.##}";
}

public sealed record VarianteCoste(string Clave, string Nombre, double U, string Nota)
{
    public override string ToString() => Nombre;
}

public sealed class CostesModelo
{
    public string Nombre = "", Resumen = "", Dominante = "", Origen = "";
    public double U;
    /// <summary>Pesos colombianos por euro (modelos/tipo_cambio.json) y su fecha; 0 si no hay archivo.</summary>
    public double EurCop;
    public string FechaCambio = "";
    public string Modelo = "";
    /// <summary>Coste comprando desde Colombia (COP mín, máx y pedidos importados) por variante, de comparativa_costes.json.</summary>
    public Dictionary<string, (double min, double max, int pedidos)> Colombia { get; } = new();
    public List<PartidaCoste> Partidas { get; } = new();

    public static string Cop(double x) =>
        "$" + (Math.Round(x / 1000.0) * 1000.0).ToString("#,0", System.Globalization.CultureInfo.GetCultureInfo("es-CO"));
    public List<VarianteCoste> Variantes { get; } = new();
    public List<(string Caso, double U, double Ahorro0, double Ahorro1)> Sensibilidad { get; } = new();

    public IEnumerable<PartidaCoste> De(VarianteCoste? v) =>
        Partidas.Where(p => p.Variante.Length == 0 || v == null || p.Variante == v.Clave);

    public static CostesModelo? Leer(string archivo)
    {
        if (!System.IO.File.Exists(archivo)) return null;
        var j = JsonNode.Parse(System.IO.File.ReadAllText(archivo))!;
        var c = new CostesModelo
        {
            Nombre = J.Str(j["nombre"]), Resumen = J.Str(j["resumen"]), U = J.Num(j["prestaciones"]?["U_brix_k2"]),
            Dominante = J.Str(j["prestaciones"]?["dominante"]), Origen = J.Str(j["prestaciones"]?["origen"]),
        };
        var cambio = System.IO.Path.Combine(System.IO.Path.GetDirectoryName(System.IO.Path.GetDirectoryName(System.IO.Path.GetFullPath(archivo)))!, "tipo_cambio.json");
        if (System.IO.File.Exists(cambio))
        {
            var t = JsonNode.Parse(System.IO.File.ReadAllText(cambio))!;
            c.EurCop = J.Num(t["EUR_COP"], 0);
            c.FechaCambio = J.Str(t["fecha"]);
        }
        c.Modelo = J.Str(j["modelo"]);
        var comp = System.IO.Path.Combine(System.IO.Path.GetDirectoryName(cambio)!, "comparativa_costes.json");
        if (System.IO.File.Exists(comp))
            foreach (var r in JsonNode.Parse(System.IO.File.ReadAllText(comp))?["modelos"]?.AsArray() ?? new JsonArray())
                if (J.Str(r?["modelo"]) == c.Modelo && r?["colombia_min_cop"] != null)
                    c.Colombia[J.Str(r["variante"])] = (J.Num(r["colombia_min_cop"]), J.Num(r["colombia_max_cop"]), (int)J.Num(r["pedidos_importados"], 0));
        foreach (var p in j["partidas"]?.AsArray() ?? new JsonArray())
            c.Partidas.Add(new PartidaCoste(J.Str(p!["grupo"]), J.Str(p["pieza"]), J.Str(p["especificacion"]), J.Num(p["cantidad"], 1),
                J.Num(p["precio_min"], 0), J.Num(p["precio_max"], 0), J.Str(p["solo_variante"]), J.Str(p["proveedor"]), c.EurCop));
        if (j["variantes"] is JsonObject vs)
            foreach (var (k, v) in vs)
                c.Variantes.Add(new VarianteCoste(k, J.Str(v!["nombre"]), J.Num(v["U_brix_k2"]), J.Str(v["nota"])));
        else c.Variantes.Add(new VarianteCoste("", c.Nombre, c.U, ""));
        foreach (var s in j["sensibilidad"]?["casos"]?.AsArray() ?? new JsonArray())
            c.Sensibilidad.Add((J.Str(s!["caso"]), J.Num(s["U_brix_k2"]), J.Num(s["ahorro_min"], 0), J.Num(s["ahorro_max"], 0)));
        return c;
    }
}
