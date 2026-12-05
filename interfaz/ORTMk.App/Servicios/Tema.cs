using System;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using Avalonia;
using Avalonia.Media;
using Avalonia.Styling;
using Avalonia.Themes.Fluent;

namespace ORTMk.Servicios;

/// <summary>Tema (claro, oscuro o el del sistema) y color de acento; se guardan en ~/.config/ortmk/interfaz.json.</summary>
public static class Tema
{
    public static readonly string[] Temas = { "Claro", "Oscuro", "Sistema" };

    public static readonly (string nombre, Color claro, Color oscuro)[] Acentos =
    {
        ("Azul", Color.Parse("#1f6fd1"), Color.Parse("#4c9be8")),
        ("Verde azulado", Color.Parse("#0f8f7e"), Color.Parse("#2cc3ab")),
        ("Naranja", Color.Parse("#d0641a"), Color.Parse("#f08a3c")),
        ("Violeta", Color.Parse("#6f42c9"), Color.Parse("#9b74ea")),
        ("Rojo", Color.Parse("#c0323c"), Color.Parse("#e8585f")),
        ("Grafito", Color.Parse("#4f5965"), Color.Parse("#9aa5b1")),
    };

    private static string Archivo => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "ortmk", "interfaz.json");

    public static (string tema, string acento) Leer()
    {
        try
        {
            var j = JsonNode.Parse(File.ReadAllText(Archivo));
            return (j?["tema"]?.GetValue<string>() ?? "Oscuro", j?["acento"]?.GetValue<string>() ?? "Azul");
        }
        catch
        {
            return ("Oscuro", "Azul");
        }
    }

    public static void Guardar(string tema, string acento)
    {
        try
        {
            Directory.CreateDirectory(Path.GetDirectoryName(Archivo)!);
            File.WriteAllText(Archivo, new JsonObject { ["tema"] = tema, ["acento"] = acento }.ToJsonString());
        }
        catch
        {
            // Las preferencias no son críticas.
        }
    }

    public static void Aplicar(string tema, string acento)
    {
        var app = Application.Current;
        if (app == null) return;
        app.RequestedThemeVariant = tema switch { "Claro" => ThemeVariant.Light, "Oscuro" => ThemeVariant.Dark, _ => ThemeVariant.Default };
        var a = Acentos.FirstOrDefault(x => x.nombre == acento);
        if (a.nombre == null) a = Acentos[0];
        var fluent = app.Styles.OfType<FluentTheme>().FirstOrDefault();
        if (fluent == null) return;
        if (fluent.Palettes.TryGetValue(ThemeVariant.Light, out var cl)) cl.Accent = a.claro;
        if (fluent.Palettes.TryGetValue(ThemeVariant.Dark, out var co)) co.Accent = a.oscuro;
    }
}
