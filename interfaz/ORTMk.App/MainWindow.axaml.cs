using System.Linq;
using Avalonia.Controls;
using Avalonia.Interactivity;
using Avalonia.Platform.Storage;

namespace ORTMk;

public partial class MainWindow : Window
{
    public MainWindow()
    {
        InitializeComponent();
        DataContext = new MainViewModel();
        // Al cambiar de modelo algunas pestañas se ocultan (p. ej., el ultra no tiene Térmico). Si la elegida se
        // oculta, Avalonia seguiría mostrando su contenido sin pestaña marcada: se pasa a la primera visible.
        var pestanas = Pestanas.Items.OfType<TabItem>().ToList();
        foreach (var t in pestanas)
            t.PropertyChanged += (_, e) =>
            {
                if (e.Property == IsVisibleProperty && !t.IsVisible && Pestanas.SelectedItem == t)
                    Pestanas.SelectedIndex = pestanas.FindIndex(x => x.IsVisible);
            };
    }

    private MainViewModel Vm => (MainViewModel)DataContext!;

    private async void AbrirDiseno_Click(object? sender, RoutedEventArgs e)
    {
        var archivos = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = "Diseño exportado del CAD (diseno.json)",
            AllowMultiple = false,
            FileTypeFilter = new[] { new FilePickerFileType("Diseño O_RTMk") { Patterns = new[] { "*.json" } } },
        });
        var ruta = archivos.FirstOrDefault()?.TryGetLocalPath();
        if (ruta != null) await Vm.CargarDiseno(ruta);
    }
}
