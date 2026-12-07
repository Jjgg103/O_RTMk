using System.Linq;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text.Json.Nodes;
using System.Threading.Tasks;

namespace ORTMk.Servicios;

/// <summary>Llama al motor C++ (ortmk) y a FreeCAD como procesos externos.</summary>
public static class Motor
{
    public static string Fmt(double x) => x.ToString("R", CultureInfo.InvariantCulture);

    /// <summary>Raíz del proyecto O_RTMk (carpeta que contiene engine/ y modelos/).</summary>
    public static string? Raiz { get; } = BuscarRaiz();

    public static string Ejecutable
    {
        get
        {
            var env = Environment.GetEnvironmentVariable("ORTMK_ENGINE");
            if (!string.IsNullOrEmpty(env)) return env;
            if (Raiz != null)
            {
                var p = Path.Combine(Raiz, "engine", "cmake-build-release", OperatingSystem.IsWindows() ? "ortmk.exe" : "ortmk");
                if (File.Exists(p)) return p;
            }
            return "ortmk";
        }
    }

    public static string? DisenoPorDefecto =>
        Raiz == null ? null : Path.Combine(Raiz, "modelos", "M1_minimo", "diseno.json");

    /// <summary>Modelos con diseño exportado: modelos/*/diseno.json, con el nombre de su costes.json si lo tiene.</summary>
    public static List<(string Nombre, string Ruta)> ModelosDisponibles()
    {
        var lista = new List<(string, string)>();
        if (Raiz == null) return lista;
        foreach (var dir in Directory.GetDirectories(Path.Combine(Raiz, "modelos")).OrderBy(d => d, StringComparer.Ordinal))
        {
            var ruta = Path.Combine(dir, "diseno.json");
            if (!File.Exists(ruta)) continue;
            var nombre = Path.GetFileName(dir).Replace('_', ' ');
            try
            {
                var c = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(Path.Combine(dir, "costes.json")));
                var n = c?["nombre"]?.GetValue<string>();
                if (!string.IsNullOrEmpty(n)) nombre = n;
            }
            catch (Exception) { /* sin costes.json: nombre de la carpeta */ }
            lista.Add((nombre, ruta));
        }
        return lista;
    }

    private static string? BuscarRaiz()
    {
        var env = Environment.GetEnvironmentVariable("ORTMK_ROOT");
        if (!string.IsNullOrEmpty(env) && Directory.Exists(env)) return env;
        for (var d = new DirectoryInfo(AppContext.BaseDirectory); d != null; d = d.Parent)
            if (Directory.Exists(Path.Combine(d.FullName, "engine")) && Directory.Exists(Path.Combine(d.FullName, "modelos")))
                return d.FullName;
        return null;
    }

    public sealed record Resultado(int Codigo, string Salida, string Error);

    public static async Task<Resultado> Ejecutar(string programa, IEnumerable<string> args, IDictionary<string, string>? entorno = null)
    {
        var psi = new ProcessStartInfo(programa)
        {
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            UseShellExecute = false,
            CreateNoWindow = true,
            // El motor (y Python) escriben UTF-8. En Windows .NET leería con la página de códigos de la consola
            // y los acentos saldrían mal («disoluciÃ³n»).
            StandardOutputEncoding = System.Text.Encoding.UTF8,
            StandardErrorEncoding = System.Text.Encoding.UTF8,
        };
        foreach (var a in args) psi.ArgumentList.Add(a);
        if (entorno != null)
            foreach (var (k, v) in entorno) psi.Environment[k] = v;
        using var p = new Process { StartInfo = psi };
        try
        {
            p.Start();
        }
        catch (Exception e)
        {
            throw new InvalidOperationException($"no se pudo ejecutar «{programa}»: {e.Message}");
        }
        var o = p.StandardOutput.ReadToEndAsync();
        var e2 = p.StandardError.ReadToEndAsync();
        await p.WaitForExitAsync();
        return new Resultado(p.ExitCode, await o, await e2);
    }

    /// <summary>Ejecuta un comando del motor con --json y devuelve el JSON.</summary>
    public static async Task<JsonNode> Json(params string[] args)
    {
        var lista = new List<string>(args) { "--json" };
        var r = await Ejecutar(Ejecutable, lista);
        if (r.Codigo != 0) throw new InvalidOperationException(Limpio(r.Error, r.Salida));
        return JsonNode.Parse(r.Salida) ?? throw new InvalidOperationException("el motor no devolvió JSON");
    }

    /// <summary>Ejecuta un comando que escribe su resultado en un archivo (--salida) y lo lee.</summary>
    public static async Task<(JsonNode json, string texto)> JsonArchivo(params string[] args)
    {
        var tmp = Path.Combine(Path.GetTempPath(), $"ortmk_{Environment.ProcessId}_{Guid.NewGuid():N}.json");
        try
        {
            var lista = new List<string>(args) { "--salida", tmp };
            var r = await Ejecutar(Ejecutable, lista);
            if (r.Codigo != 0) throw new InvalidOperationException(Limpio(r.Error, r.Salida));
            var json = JsonNode.Parse(await File.ReadAllTextAsync(tmp)) ?? throw new InvalidOperationException("resultado vacío");
            return (json, r.Salida);
        }
        finally
        {
            try { File.Delete(tmp); } catch { /* temporal */ }
        }
    }

    public static async Task<string> Texto(params string[] args)
    {
        var r = await Ejecutar(Ejecutable, args);
        if (r.Codigo != 0) throw new InvalidOperationException(Limpio(r.Error, r.Salida));
        return r.Salida;
    }

    /// <summary>Re-exporta el diseño desde el archivo de FreeCAD (CAD → diseno.json).</summary>
    public static async Task<string> ExportarDesdeFreeCad(string fcstd, string disenoJson)
    {
        var script = Path.Combine(Path.GetDirectoryName(fcstd) ?? ".", "exportar_diseno.py");
        if (!File.Exists(script)) throw new InvalidOperationException($"no se encuentra {script}");
        var freecad = Environment.GetEnvironmentVariable("FREECADCMD") ?? "freecadcmd";
        var r = await Ejecutar(freecad, new[] { script }, new Dictionary<string, string>
        {
            ["ORTMK_FCSTD"] = fcstd,
            ["ORTMK_DISENO"] = disenoJson,
        });
        var linea = "";
        foreach (var l in (r.Salida + "\n" + r.Error).Split('\n'))
        {
            var i = l.IndexOf("exportar:", StringComparison.Ordinal);
            if (i >= 0) linea = l[i..].Trim();
        }
        if (r.Codigo != 0 || !linea.Contains('→')) throw new InvalidOperationException(linea.Length > 0 ? linea : Limpio(r.Error, r.Salida));
        return linea;
    }

    private static string Limpio(string err, string outp)
    {
        var s = (err + "\n" + outp).Trim();
        return s.Length > 600 ? s[..600] + "…" : (s.Length == 0 ? "error desconocido del motor" : s);
    }
}
