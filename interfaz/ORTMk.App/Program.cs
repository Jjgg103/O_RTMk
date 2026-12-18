using System;
using Avalonia;
using Avalonia.Media;

namespace ORTMk;

internal static class Program
{
    [STAThread]
    public static void Main(string[] args)
    {
        // ORTMK_TRAZA=1: mensajes de diagnóstico (p. ej., si la vista 3D no encuentra OpenGL) en la consola.
        if (Environment.GetEnvironmentVariable("ORTMK_TRAZA") is { Length: > 0 })
            System.Diagnostics.Trace.Listeners.Add(new System.Diagnostics.ConsoleTraceListener());
        var app = AppBuilder.Configure<App>().UsePlatformDetect().WithInterFont().LogToTrace()
            // Texto dibujado a mano (gráficas, diagramas, vista 3D) con DejaVu Sans, la fuente por defecto de Linux, también
            // en Windows, donde si no sale Segoe UI: así la interfaz se ve igual en los dos.
            .With(new FontManagerOptions { DefaultFamilyName = "avares://ORTMk/Assets/Fuentes#DejaVu Sans" });
        // ORTMK_GL_SOFTWARE=1: admite OpenGL por software (llvmpipe), que Avalonia rechaza por defecto. Sirve para
        // probar la vista 3D en una pantalla virtual (Xvfb); con tarjeta gráfica no hace falta.
        if (Environment.GetEnvironmentVariable("ORTMK_GL_SOFTWARE") is { Length: > 0 })
            app = app.With(new X11PlatformOptions { GlxRendererBlacklist = Array.Empty<string>() });
        app.StartWithClassicDesktopLifetime(args);
    }
}
