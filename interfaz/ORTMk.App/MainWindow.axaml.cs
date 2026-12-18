using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Platform.Storage;
using ORTMk.Servicios;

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

        Reproductor.Terminado += async (_, _) => await CerrarVideo();
        Reproductor.CerrarPedido += async (_, _) => await CerrarVideo();
        // En túnel, para que la barra espaciadora no la coja antes el botón que tenga el foco.
        AddHandler(KeyDownEvent, TeclaVideo, RoutingStrategies.Tunnel);
        Closing += (_, _) => Reproductor.Detener();
        Opened += (_, _) => AjustarAPantalla();
    }

    /// <summary>
    /// La ventana pide 1440×920 unidades. En Windows con escalado al 125–150 % eso no cabe en la pantalla (a 150 %,
    /// 1920×1080 son 1280×720 unidades) y el sistema la recorta: la barra de estado y parte de las vistas quedan
    /// fuera. Si no cabe en la zona útil de la pantalla, se maximiza.
    /// </summary>
    private void AjustarAPantalla()
    {
        var pantalla = Screens.ScreenFromWindow(this) ?? Screens.Primary;
        if (pantalla == null) return;
        var util = pantalla.WorkingArea.Size.ToSize(pantalla.Scaling);
        if (Width > util.Width || Height + 40 > util.Height)  // + barra de título
            WindowState = WindowState.Maximized;
    }

    // ---- video de Montaje: entra y sale fundiendo a negro ----
    private bool _videoAbierto, _cerrandoVideo;
    private Task _aperturaVideo = Task.CompletedTask;

    private async void Animation_Click(object? sender, RoutedEventArgs e)
    {
        var ruta = Vm.RutaVideo;
        if (ruta == null || _videoAbierto) return;
        if (!Video.Disponible(out var error))
        {
            // Sin FFmpeg: que lo abra el reproductor del sistema.
            try
            {
                var abrir = OperatingSystem.IsWindows() ? "explorer" : OperatingSystem.IsMacOS() ? "open" : "xdg-open";
                Process.Start(new ProcessStartInfo(abrir, $"\"{ruta}\"") { UseShellExecute = false });
                Vm.Estado = $"Video abierto con el reproductor del sistema: {error}";
            }
            catch (Exception ex) { Vm.Estado = $"No se pudo abrir el video: {error}; {ex.Message}"; }
            return;
        }
        _videoAbierto = true;
        _aperturaVideo = Abrir();
        await _aperturaVideo;

        async Task Abrir()
        {
            await Fundido(1, 0.5);
            Reproductor.IsVisible = true;
            Reproductor.Reproducir(ruta, $"{Vm.ModeloSel?.Nombre ?? Path.GetFileNameWithoutExtension(ruta)} · vista explosionada");
            Reproductor.Focus();
            await Fundido(0, 0.6);
        }
    }

    /// <summary>Al acabar o al cerrar: la imagen se oscurece despacio hasta negro (el video sigue debajo), se quita,
    /// y la pantalla vuelve a aclararse ya con Montaje.</summary>
    private async Task CerrarVideo()
    {
        if (!_videoAbierto || _cerrandoVideo) return;
        _cerrandoVideo = true;
        await _aperturaVideo;   // si el video falla al abrir, que no se crucen los dos fundidos
        await Fundido(1, 1.6);
        Reproductor.Detener();
        Reproductor.IsVisible = false;
        await Task.Delay(300);
        await Fundido(0, 1.2);
        _cerrandoVideo = false;
        _videoAbierto = false;
    }

    private async Task Fundido(double hasta, double segundos)
    {
        Cortina.IsVisible = true;
        double desde = Cortina.Opacity;
        var reloj = Stopwatch.StartNew();
        while (true)
        {
            double u = Math.Min(1, reloj.Elapsed.TotalSeconds / segundos);
            Cortina.Opacity = desde + (hasta - desde) * u * u * (3 - 2 * u);
            if (u >= 1) break;
            await Task.Delay(15);
        }
        if (hasta <= 0) Cortina.IsVisible = false;   // transparente, pero taparía los clics
    }

    private async void TeclaVideo(object? sender, KeyEventArgs e)
    {
        if (!_videoAbierto || _cerrandoVideo) return;
        if (e.Key == Key.Escape) { e.Handled = true; await CerrarVideo(); }
        else if (e.Key == Key.Space) { e.Handled = true; Reproductor.Pausar(!Reproductor.EnPausa); }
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
