using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Threading.Tasks;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Data;
using Avalonia.Layout;
using Avalonia.Threading;
using ORTMk.Servicios;

namespace ORTMk.Vistas;

/// <summary>Una muestra del catálogo del motor («ortmk muestras»): clave, nombre, magnitud de la
/// concentración y su rango. Sin magnitud, la muestra no lleva parámetro (agua, aceites, aire).</summary>
public sealed record TipoMuestra(string Clave, string Nombre, string Magnitud, double Min, double Max, double Defecto,
    string Fuente, double ND20)
{
    public bool ConValor => Magnitud.Length > 0;
    public override string ToString() => Nombre;
}

/// <summary>Catálogo de muestras: lo pide al motor una vez («ortmk muestras --json»); si el motor no responde,
/// usa una copia fija. Añade el aire y una muestra genérica dada por su índice nD a 20 °C.</summary>
public static class CatalogoMuestras
{
    private static readonly TipoMuestra Aire = new("aire", "aire (sin muestra)", "", 0, 0, 0, "Ciddor (1996)", 1.000272);
    private static readonly TipoMuestra Indice = new("n", "otra: índice nD20 dado", "índice nD a 20 °C", 1.0, 2.0, 1.4,
        "dispersión y dn/dT del agua salvo que se den (n:<nD>[:V[:dn/dT]])", double.NaN);

    public static List<TipoMuestra> Fijo { get; } = new()
    {
        new("agua", "agua pura", "", 0, 0, 0, "IAPWS R9-97", 1.33298),
        new("sacarosa", "disolución de sacarosa", "sacarosa (°Bx)", 0, 85, 20, "ICUMSA", 1.36384),
        new("glucosa", "disolución de glucosa", "glucosa (% en masa)", 0, 40, 10, "CRC Handbook", 1.3477),
        new("sal", "salmuera (NaCl)", "NaCl (% en masa)", 0, 26, 10, "CRC Handbook", 1.3505),
        new("agua_mar", "agua de mar", "salinidad (‰)", 0, 45, 35, "Quan y Fry (1995)", 1.33913),
        new("etanol", "mezcla de etanol y agua", "etanol (% en masa)", 0, 100, 12, "CRC Handbook", 1.34098),
        new("glicerina", "mezcla de glicerina y agua", "glicerina (% en masa)", 0, 100, 50, "CRC Handbook", 1.3981),
        new("miel", "miel", "humedad (% de agua)", 13, 25, 18, "Chataway / AOAC 969.38", 1.4915),
        new("aceite_oliva", "aceite de oliva virgen", "", 0, 0, 0, "Codex Stan 33", 1.469),
        new("aceite_girasol", "aceite de girasol", "", 0, 0, 0, "Codex Stan 210", 1.4718),
        Aire, Indice,
    };

    private static Task<List<TipoMuestra>>? _carga;
    public static Task<List<TipoMuestra>> Cargar() => _carga ??= CargarDelMotor();

    private static async Task<List<TipoMuestra>> CargarDelMotor()
    {
        try
        {
            var j = await Motor.Json("muestras");
            var lista = new List<TipoMuestra>();
            foreach (var m in j.AsArray())
            {
                if (m == null) continue;
                string spec = m["muestra"]?.GetValue<string>() ?? "";
                var partes = spec.Split(':');
                double def = partes.Length > 1 && double.TryParse(partes[1], NumberStyles.Float, CultureInfo.InvariantCulture, out var d) ? d : 0;
                var r = m["rango"]?.AsArray();
                lista.Add(new TipoMuestra(partes[0], m["nombre"]?.GetValue<string>() ?? partes[0], m["magnitud"]?.GetValue<string>() ?? "",
                    r != null && r.Count > 1 ? r[0]!.GetValue<double>() : 0, r != null && r.Count > 1 ? r[1]!.GetValue<double>() : 0, def,
                    m["fuente"]?.GetValue<string>() ?? "", m["nD20"]?.GetValue<double>() ?? double.NaN));
            }
            if (lista.Count == 0) return Fijo;
            lista.Add(Aire);
            lista.Add(Indice);
            return lista;
        }
        catch
        {
            return Fijo;
        }
    }
}

/// <summary>
/// Selector de muestra: un desplegable con el catálogo y, si la muestra lleva concentración, una casilla para
/// su valor con la magnitud y el rango. Compone la especificación que entiende el motor («sacarosa:20»,
/// «agua», «n:1.47») en la propiedad <see cref="Muestra"/>, que se enlaza en los dos sentidos.
/// </summary>
public class SelectorMuestra : UserControl
{
    public static readonly StyledProperty<string> MuestraProperty =
        AvaloniaProperty.Register<SelectorMuestra, string>(nameof(Muestra), "sacarosa:20", defaultBindingMode: BindingMode.TwoWay);

    public string Muestra
    {
        get => GetValue(MuestraProperty);
        set => SetValue(MuestraProperty, value);
    }

    private readonly ComboBox _tipo = new() { HorizontalAlignment = HorizontalAlignment.Stretch };
    private readonly TextBox _valor = new() { Width = 64, VerticalAlignment = VerticalAlignment.Top };
    private readonly TextBlock _magnitud = new() { VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(6, 0, 0, 0),
        TextWrapping = Avalonia.Media.TextWrapping.Wrap, FontSize = 12 };
    private readonly Grid _filaValor;
    private List<TipoMuestra> _lista = CatalogoMuestras.Fijo;
    private bool _ocupado;
    private readonly Dictionary<string, string> _ultimoValor = new();

    public SelectorMuestra()
    {
        _filaValor = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,*"), Margin = new Thickness(0, 4, 0, 0) };
        Grid.SetColumn(_magnitud, 1);
        _filaValor.Children.Add(_valor);
        _filaValor.Children.Add(_magnitud);
        VerticalAlignment = VerticalAlignment.Top;
        Content = new StackPanel { Children = { _tipo, _filaValor } };
        _tipo.ItemsSource = _lista;
        _tipo.SelectionChanged += (_, _) =>
        {
            if (_ocupado || _tipo.SelectedItem is not TipoMuestra t) return;
            if (t.ConValor)
            {
                // Al cambiar de muestra, su último valor o el de ejemplo del catálogo (no el de la anterior).
                _ocupado = true;
                _valor.Text = _ultimoValor.TryGetValue(t.Clave, out var v) ? v : t.Defecto.ToString(CultureInfo.InvariantCulture);
                _ocupado = false;
            }
            ActualizarFila();
            Componer();
        };
        _valor.TextChanged += (_, _) => { if (!_ocupado) Componer(); };
        Desglosar(Muestra);
        _ = CargarCatalogo();
    }

    private async Task CargarCatalogo()
    {
        var lista = await CatalogoMuestras.Cargar();
        await Dispatcher.UIThread.InvokeAsync(() =>
        {
            _lista = lista;
            _ocupado = true;
            _tipo.ItemsSource = _lista;
            _ocupado = false;
            Desglosar(Muestra);
        });
    }

    protected override void OnPropertyChanged(AvaloniaPropertyChangedEventArgs change)
    {
        base.OnPropertyChanged(change);
        if (change.Property == MuestraProperty && !_ocupado) Desglosar(change.GetNewValue<string>());
    }

    /// <summary>Muestra → desplegable y casilla. Una especificación desconocida se conserva tal cual.</summary>
    private void Desglosar(string? spec)
    {
        spec = (spec ?? "").Trim();
        int i = spec.IndexOf(':');
        string clave = i < 0 ? spec : spec[..i];
        string resto = i < 0 ? "" : spec[(i + 1)..];
        var t = _lista.FirstOrDefault(x => x.Clave.Equals(clave, StringComparison.OrdinalIgnoreCase));
        _ocupado = true;
        _tipo.SelectedItem = t;
        if (t != null && t.ConValor)
        {
            _valor.Text = resto.Length > 0 ? resto : t.Defecto.ToString(CultureInfo.InvariantCulture);
            _ultimoValor[t.Clave] = _valor.Text;
        }
        _ocupado = false;
        ActualizarFila();
    }

    private void ActualizarFila()
    {
        var t = _tipo.SelectedItem as TipoMuestra;
        _filaValor.IsVisible = t?.ConValor == true;
        if (t == null) return;
        _magnitud.Text = t.ConValor
            ? string.Format(CultureInfo.GetCultureInfo("es-ES"), "{0}, de {1:0.##} a {2:0.##}", t.Magnitud, t.Min, t.Max)
            : "";
        string tip = t.Nombre + (double.IsNaN(t.ND20) ? "" : string.Format(CultureInfo.GetCultureInfo("es-ES"), " · nD20 = {0:0.0000}", t.ND20))
                     + (t.Fuente.Length > 0 ? " · " + t.Fuente : "");
        ToolTip.SetTip(_tipo, tip);
    }

    /// <summary>Desplegable y casilla → especificación del motor (decimales con punto).</summary>
    private void Componer()
    {
        if (_tipo.SelectedItem is not TipoMuestra t) return;
        string spec = t.Clave;
        if (t.ConValor)
        {
            string v = (_valor.Text ?? "").Trim().Replace(',', '.');
            if (v.Length == 0) return;
            _ultimoValor[t.Clave] = v;
            spec += ":" + v;
        }
        _ocupado = true;
        Muestra = spec;
        _ocupado = false;
    }
}
