using System;
using System.Diagnostics;
using System.Threading;
using System.Threading.Tasks;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform;
using Avalonia.Threading;
using ORTMk.Servicios;

namespace ORTMk.Vistas;

/// <summary>
/// Reproduce un MP4 sobre fondo negro, con una barra abajo (pausa, avance, cerrar). Un hilo decodifica con FFmpeg
/// en tres mapas de bits que se turnan: mientras uno está en pantalla, otro se llena, así nunca se escribe en el
/// que se está dibujando. Cada fotograma se enseña a su hora (su marca de tiempo frente a un reloj que se para
/// con la pausa).
/// </summary>
public sealed class ReproductorVideo : Grid
{
    private readonly Image _imagen = new() { Stretch = Stretch.Uniform };
    private readonly Button _pausa = new() { Width = 44, Height = 32 };
    // Iconos dibujados: la fuente de la interfaz no trae los caracteres ⏸ y ▶ de los reproductores.
    private static readonly Geometry IconoPausa = Geometry.Parse("M 0,0 H 4 V 14 H 0 Z M 8,0 H 12 V 14 H 8 Z");
    private static readonly Geometry IconoSeguir = Geometry.Parse("M 0,0 L 12,7 L 0,14 Z");
    private readonly ProgressBar _avance = new() { Minimum = 0, Maximum = 1, Height = 6, VerticalAlignment = VerticalAlignment.Center };
    private readonly TextBlock _tiempo = new() { Foreground = Brushes.White, VerticalAlignment = VerticalAlignment.Center, FontSize = 13 };
    private readonly TextBlock _titulo = new() { Foreground = Brushes.White, VerticalAlignment = VerticalAlignment.Center, FontSize = 13, Opacity = 0.8 };

    private CancellationTokenSource? _cancelar;
    private Task? _hilo;
    private readonly Stopwatch _reloj = new();
    private readonly ManualResetEventSlim _enMarcha = new(true);

    /// <summary>El video llegó al final.</summary>
    public event EventHandler? Terminado;
    /// <summary>El usuario pulsó «Cerrar» (o Esc, desde la ventana).</summary>
    public event EventHandler? CerrarPedido;

    public bool EnPausa => !_enMarcha.IsSet;

    public ReproductorVideo()
    {
        Background = Brushes.Black;
        RowDefinitions = new RowDefinitions("*,Auto");
        Children.Add(_imagen);
        _pausa.Content = Icono(IconoPausa);

        var cerrar = new Button { Content = "Cerrar ✕" };
        cerrar.Click += (_, _) => CerrarPedido?.Invoke(this, EventArgs.Empty);
        _pausa.Click += (_, _) => Pausar(!EnPausa);
        ToolTip.SetTip(_pausa, "Pausa / seguir (barra espaciadora)");
        ToolTip.SetTip(cerrar, "Cerrar el video (Esc)");

        var barra = new Grid
        {
            ColumnDefinitions = new ColumnDefinitions("Auto,Auto,*,Auto,Auto"),
            Margin = new Thickness(12, 8),
        };
        barra.Children.Add(_pausa);
        Grid.SetColumn(_titulo, 1); _titulo.Margin = new Thickness(12, 0); barra.Children.Add(_titulo);
        Grid.SetColumn(_avance, 2); barra.Children.Add(_avance);
        Grid.SetColumn(_tiempo, 3); _tiempo.Margin = new Thickness(12, 0); barra.Children.Add(_tiempo);
        Grid.SetColumn(cerrar, 4); barra.Children.Add(cerrar);
        var fondoBarra = new Border { Background = new SolidColorBrush(Color.FromRgb(18, 18, 20)), Child = barra };
        Grid.SetRow(fondoBarra, 1);
        Children.Add(fondoBarra);
    }

    public void Reproducir(string ruta, string titulo)
    {
        Detener();
        _titulo.Text = titulo;
        _avance.Value = 0;
        _tiempo.Text = "";
        _imagen.Source = null;
        _enMarcha.Set();
        _pausa.Content = Icono(IconoPausa);
        _cancelar = new CancellationTokenSource();
        var token = _cancelar.Token;
        _hilo = Task.Run(() => Bucle(ruta, token), token);
    }

    public void Pausar(bool pausa)
    {
        if (_hilo == null) return;
        if (pausa) { _enMarcha.Reset(); _reloj.Stop(); _pausa.Content = Icono(IconoSeguir); }
        else { _reloj.Start(); _enMarcha.Set(); _pausa.Content = Icono(IconoPausa); }
    }

    /// <summary>Para el hilo. La imagen se queda con el último fotograma hasta que se quite la vista.</summary>
    public void Detener()
    {
        if (_cancelar == null) return;
        _cancelar.Cancel();
        _enMarcha.Set();
        try { _hilo?.Wait(2000); } catch { /* cancelado */ }
        _cancelar.Dispose();
        _cancelar = null;
        _hilo = null;
    }

    private void Bucle(string ruta, CancellationToken token)
    {
        try
        {
            using var dec = new DecodificadorVideo(ruta);
            var mapas = new WriteableBitmap[3];
            for (int i = 0; i < mapas.Length; i++)
                mapas[i] = new WriteableBitmap(new PixelSize(dec.Ancho, dec.Alto), new Vector(96, 96), PixelFormat.Bgra8888, AlphaFormat.Opaque);
            int k = 0;
            double? t0 = null;
            _reloj.Restart();
            while (!token.IsCancellationRequested)
            {
                var mapa = mapas[k];
                double? t;
                using (var fb = mapa.Lock())
                    t = dec.Siguiente(fb.Address, fb.RowBytes);
                if (t == null) break;
                t0 ??= t;
                // Esperar a la hora del fotograma (y quedarse quieto mientras esté en pausa).
                while (!token.IsCancellationRequested)
                {
                    _enMarcha.Wait(token);
                    var falta = (t.Value - t0.Value) - _reloj.Elapsed.TotalSeconds;
                    if (falta <= 0.002) break;
                    Thread.Sleep(TimeSpan.FromSeconds(Math.Min(falta, 0.05)));
                }
                if (token.IsCancellationRequested) break;
                double pos = t.Value - t0.Value, dur = dec.Duracion;
                Dispatcher.UIThread.Post(() =>
                {
                    if (token.IsCancellationRequested) return;
                    _imagen.Source = mapa;
                    _imagen.InvalidateVisual();
                    _avance.Value = dur > 0 ? Math.Clamp(pos / dur, 0, 1) : 0;
                    _tiempo.Text = $"{Reloj(pos)} / {Reloj(dur)}";
                });
                k = (k + 1) % mapas.Length;
            }
            if (!token.IsCancellationRequested)
                Dispatcher.UIThread.Post(() => { _avance.Value = 1; Terminado?.Invoke(this, EventArgs.Empty); });
        }
        catch (OperationCanceledException) { }
        catch (Exception e)
        {
            Dispatcher.UIThread.Post(() =>
            {
                _tiempo.Text = "Error: " + e.Message;
                Terminado?.Invoke(this, EventArgs.Empty);
            });
        }
    }

    private static PathIcon Icono(Geometry g) => new() { Data = g, Width = 12, Height = 14 };

    private static string Reloj(double s) => s < 0 ? "0:00" : $"{(int)s / 60}:{(int)s % 60:00}";
}
