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
