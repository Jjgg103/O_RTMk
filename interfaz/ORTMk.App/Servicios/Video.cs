using System;
using System.IO;
using FFmpeg.AutoGen;

namespace ORTMk.Servicios;

/// <summary>
/// Videos de vista explosionada (docs/video/generar.py) y su decodificación con FFmpeg.
/// En Linux se usan las bibliotecas del sistema (libavcodec.so.62…, FFmpeg 8); en Windows, las DLL de la carpeta
/// ffmpeg\ junto a ORTMk.exe (las pone empaquetar_windows.sh). ORTMK_FFMPEG cambia esa carpeta.
/// </summary>
public static class Video
{
    /// <summary>Carpetas donde se buscan los MP4, en orden: ORTMK_VIDEOS, videos/ del proyecto y ../O_RTMk_videos.</summary>
    public static string? Buscar(string carpetaModelo)
    {
        var nombre = Path.GetFileName(Path.TrimEndingDirectorySeparator(carpetaModelo)) + ".mp4";
        var env = Environment.GetEnvironmentVariable("ORTMK_VIDEOS");
        var candidatas = new[]
        {
            string.IsNullOrEmpty(env) ? null : env,
            Motor.Raiz == null ? null : Path.Combine(Motor.Raiz, "videos"),
            Motor.Raiz == null ? null : Path.Combine(Path.GetDirectoryName(Motor.Raiz) ?? Motor.Raiz, "O_RTMk_videos"),
        };
        foreach (var c in candidatas)
            if (c != null && File.Exists(Path.Combine(c, nombre)))
                return Path.Combine(c, nombre);
        return null;
    }

    private static bool? _cargado;
    private static string _errorCarga = "";

    /// <summary>Carga FFmpeg una sola vez. Si falla, error explica por qué.</summary>
    public static bool Disponible(out string error)
    {
        if (_cargado == null)
        {
            try
            {
                var env = Environment.GetEnvironmentVariable("ORTMK_FFMPEG");
                ffmpeg.RootPath = !string.IsNullOrEmpty(env) ? env
                    : OperatingSystem.IsWindows() ? Path.Combine(AppContext.BaseDirectory, "ffmpeg")
                    : "";   // Linux: el cargador del sistema busca libavcodec.so.62 en sus rutas
                DynamicallyLoadedBindings.Initialize();
                _ = ffmpeg.av_version_info();
                ffmpeg.av_log_set_level(ffmpeg.AV_LOG_ERROR);
                _cargado = true;
            }
            catch (Exception e)
            {
                _cargado = false;
                _errorCarga = "no se pudo cargar FFmpeg 8 (" + (e.InnerException?.Message ?? e.Message) + ")";
            }
        }
        error = _errorCarga;
        return _cargado == true;
    }
}

/// <summary>Lee un video fotograma a fotograma y lo convierte a BGRA.</summary>
public sealed unsafe class DecodificadorVideo : IDisposable
{
    private AVFormatContext* _fc;
    private AVCodecContext* _cc;
    private AVPacket* _pk;
    private AVFrame* _fr;
    private SwsContext* _sws;
    private readonly int _flujo;
    private readonly double _base;
    private bool _finLectura;

    public int Ancho { get; }
    public int Alto { get; }
    public double Duracion { get; }
    public double Fps { get; }

    public DecodificadorVideo(string ruta)
    {
        if (!Video.Disponible(out var err)) throw new InvalidOperationException(err);
        AVFormatContext* fc = null;
        Comprobar(ffmpeg.avformat_open_input(&fc, ruta, null, null), "abrir el video");
        _fc = fc;
        Comprobar(ffmpeg.avformat_find_stream_info(_fc, null), "leer el video");
        AVCodec* cod = null;
        _flujo = ffmpeg.av_find_best_stream(_fc, AVMediaType.AVMEDIA_TYPE_VIDEO, -1, -1, &cod, 0);
        Comprobar(_flujo, "buscar la pista de video");
        var st = _fc->streams[_flujo];
        _cc = ffmpeg.avcodec_alloc_context3(cod);
        Comprobar(ffmpeg.avcodec_parameters_to_context(_cc, st->codecpar), "preparar el decodificador");
        _cc->thread_count = 0;   // tantos hilos como núcleos
        Comprobar(ffmpeg.avcodec_open2(_cc, cod, null), "abrir el decodificador");
        _pk = ffmpeg.av_packet_alloc();
        _fr = ffmpeg.av_frame_alloc();
        _base = ffmpeg.av_q2d(st->time_base);
        Ancho = _cc->width;
        Alto = _cc->height;
        var fps = ffmpeg.av_q2d(st->avg_frame_rate);
        Fps = fps > 0 ? fps : 30;
        Duracion = _fc->duration > 0 ? _fc->duration / (double)ffmpeg.AV_TIME_BASE : st->duration * _base;
    }

    private static void Comprobar(int r, string que)
    {
        if (r >= 0) return;
        var buf = stackalloc byte[256];
        ffmpeg.av_strerror(r, buf, 256);
        throw new InvalidOperationException($"no se pudo {que}: {new string((sbyte*)buf)}");
    }

    /// <summary>
    /// Decodifica el siguiente fotograma en destino (BGRA, stride bytes por fila, Ancho × Alto).
    /// Devuelve su instante en segundos, o null al final del video.
    /// </summary>
    public double? Siguiente(IntPtr destino, int stride)
    {
        while (true)
        {
            int r = ffmpeg.avcodec_receive_frame(_cc, _fr);
            if (r >= 0)
            {
                _sws = ffmpeg.sws_getCachedContext(_sws, _fr->width, _fr->height, (AVPixelFormat)_fr->format,
                    Ancho, Alto, AVPixelFormat.AV_PIX_FMT_BGRA, (int)SwsFlags.SWS_BILINEAR, null, null, null);
                var dst = new byte*[] { (byte*)destino, null, null, null };
                var ls = new[] { stride, 0, 0, 0 };
                ffmpeg.sws_scale(_sws, _fr->data.ToArray(), _fr->linesize.ToArray(), 0, _fr->height, dst, ls);
                long pts = _fr->best_effort_timestamp;
                ffmpeg.av_frame_unref(_fr);
                return pts == ffmpeg.AV_NOPTS_VALUE ? null : pts * _base;
            }
            if (r == ffmpeg.AVERROR_EOF) return null;
            if (r != ffmpeg.AVERROR(ffmpeg.EAGAIN)) Comprobar(r, "decodificar");
            // Hace falta otro paquete.
            if (_finLectura) return null;
            if (ffmpeg.av_read_frame(_fc, _pk) < 0)
            {
                _finLectura = true;
                ffmpeg.avcodec_send_packet(_cc, null);   // vaciar lo que quede en el decodificador
                continue;
            }
            if (_pk->stream_index == _flujo) ffmpeg.avcodec_send_packet(_cc, _pk);
            ffmpeg.av_packet_unref(_pk);
        }
    }

    public void Dispose()
    {
        if (_sws != null) { ffmpeg.sws_freeContext(_sws); _sws = null; }
        if (_fr != null) { var f = _fr; ffmpeg.av_frame_free(&f); _fr = null; }
        if (_pk != null) { var p = _pk; ffmpeg.av_packet_free(&p); _pk = null; }
        if (_cc != null) { var c = _cc; ffmpeg.avcodec_free_context(&c); _cc = null; }
        if (_fc != null) { var f = _fc; ffmpeg.avformat_close_input(&f); _fc = null; }
    }
}
