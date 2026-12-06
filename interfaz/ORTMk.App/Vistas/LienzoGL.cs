using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Media;
using Avalonia.OpenGL;
using Avalonia.OpenGL.Controls;
using Avalonia.Threading;
using ORTMk.Modelos;

namespace ORTMk.Vistas;

/// <summary>
/// Dibujo de la escena 3D de <see cref="Vista3D"/> en la tarjeta gráfica. La malla del CAD se sube una vez
/// (posición y normal de cada vértice) y en cada fotograma solo cambian la matriz de la cámara y el color de cada
/// sólido, de modo que girar o acercar no recalcula nada en el procesador. Búfer de profundidad (sin los errores de
/// orden del algoritmo del pintor), antialiasing por multimuestreo, piezas opacas primero y translúcidas después,
/// ordenadas de atrás adelante. El corte por el plano del láser se hace en el sombreador (descarta y &gt; 0).
/// </summary>
internal sealed unsafe class LienzoGL : OpenGlControlBase
{
    private readonly Vista3D _v;
    public LienzoGL(Vista3D v) => _v = v;

    public bool Inicializado { get; private set; }
    public bool Fallo { get; private set; }
    public string Error { get; private set; } = "";

    public void Pedir() => RequestNextFrameRendering();

    // ---- constantes de OpenGL ----
    private const int ARRAY_BUFFER = 0x8892, STATIC_DRAW = 0x88E4, DYNAMIC_DRAW = 0x88E8, FLOAT = 0x1406, UNSIGNED_BYTE = 0x1401;
    private const int TRIANGLES = 4, LINES = 1, TRIANGLE_STRIP = 5;
    private const int DEPTH_TEST = 0x0B71, BLEND = 0x0BE2, CULL_FACE = 0x0B44, SCISSOR_TEST = 0x0C11, POLYGON_OFFSET_FILL = 0x8037;
    private const int SRC_ALPHA = 0x0302, ONE_MINUS_SRC_ALPHA = 0x0303, ONE = 1, ZERO = 0, LEQUAL = 0x0203;
    private const int COLOR_BUFFER_BIT = 0x4000, DEPTH_BUFFER_BIT = 0x0100;
    private const int VERTEX_SHADER = 0x8B31, FRAGMENT_SHADER = 0x8B30, COMPILE_STATUS = 0x8B81, LINK_STATUS = 0x8B82;
    private const int TEXTURE_2D = 0x0DE1, TEXTURE0 = 0x84C0, RGBA = 0x1908, NEAREST = 0x2600;
    private const int TEXTURE_MIN_FILTER = 0x2801, TEXTURE_MAG_FILTER = 0x2800, TEXTURE_WRAP_S = 0x2802, TEXTURE_WRAP_T = 0x2803, CLAMP_TO_EDGE = 0x812F;
    private const int UNPACK_ALIGNMENT = 0x0CF5;
    private const int FRAMEBUFFER = 0x8D40, READ_FRAMEBUFFER = 0x8CA8, DRAW_FRAMEBUFFER = 0x8CA9, RENDERBUFFER = 0x8D41;
    private const int COLOR_ATTACHMENT0 = 0x8CE0, DEPTH_ATTACHMENT = 0x8D00, FRAMEBUFFER_COMPLETE = 0x8CD5;
    private const int RGBA8 = 0x8058, DEPTH_COMPONENT24 = 0x81A6, DEPTH_COMPONENT16 = 0x81A5, MAX_SAMPLES = 0x8D57;

    // ---- funciones (se cargan con GetProcAddress: así no dependen de lo que exponga GlInterface) ----
    private delegate* unmanaged<int, int*, void> _genBuffers, _genTextures, _genFramebuffers, _genRenderbuffers, _genVertexArrays;
    private delegate* unmanaged<int, int*, void> _deleteBuffers, _deleteTextures, _deleteFramebuffers, _deleteRenderbuffers, _deleteVertexArrays;
    private delegate* unmanaged<int, int, void> _bindBuffer, _bindTexture, _bindFramebuffer, _bindRenderbuffer;
    private delegate* unmanaged<int, void> _bindVertexArray;
    private delegate* unmanaged<int, nint, void*, int, void> _bufferData;
    private delegate* unmanaged<int, int> _createShader;
    private delegate* unmanaged<int> _createProgram;
    private delegate* unmanaged<int, int, byte**, int*, void> _shaderSource;
    private delegate* unmanaged<int, void> _compileShader, _linkProgram, _useProgram, _deleteShader, _deleteProgram;
    private delegate* unmanaged<int, int, int*, void> _getShaderiv, _getProgramiv;
    private delegate* unmanaged<int, int, int*, byte*, void> _getShaderInfoLog, _getProgramInfoLog;
    private delegate* unmanaged<int, int, void> _attachShader;
    private delegate* unmanaged<int, int, byte*, void> _bindAttribLocation;
    private delegate* unmanaged<int, byte*, int> _getUniformLocation;
    private delegate* unmanaged<int, int, byte, float*, void> _uniformMatrix4fv;
    private delegate* unmanaged<int, float, float, float, float, void> _uniform4f;
    private delegate* unmanaged<int, float, float, float, void> _uniform3f;
    private delegate* unmanaged<int, float, void> _uniform1f;
    private delegate* unmanaged<int, int, void> _uniform1i;
    private delegate* unmanaged<int, int, int, byte, int, nint, void> _vertexAttribPointer;
    private delegate* unmanaged<int, void> _enableVertexAttribArray, _disableVertexAttribArray;
    private delegate* unmanaged<int, int, int, void> _drawArrays;
    private delegate* unmanaged<int, void> _enable, _disable, _clear, _depthFunc, _activeTexture;
    private delegate* unmanaged<byte, void> _depthMask;
    private delegate* unmanaged<float, float, float, float, void> _clearColor;
    private delegate* unmanaged<double, void> _clearDepth;
    private delegate* unmanaged<float, void> _clearDepthf;
    private delegate* unmanaged<int, int, int, int, void> _viewport, _blendFuncSeparate;
    private delegate* unmanaged<float, float, void> _polygonOffset;
    private delegate* unmanaged<int, int, int, void> _texParameteri;
    private delegate* unmanaged<int, int, int, int, int, int, int, int, void*, void> _texImage2D;
    private delegate* unmanaged<int, int, void> _pixelStorei;
    private delegate* unmanaged<int, int, int, int, int, void> _renderbufferStorageMultisample;
    private delegate* unmanaged<int, int, int, int, void> _renderbufferStorage;
    private delegate* unmanaged<int, int, int, int, void> _framebufferRenderbuffer;
    private delegate* unmanaged<int, int> _checkFramebufferStatus;
    private delegate* unmanaged<int, int, int, int, int, int, int, int, int, int, void> _blitFramebuffer;
    private delegate* unmanaged<int, int*, void> _getIntegerv;

    private void Cargar(GlInterface gl)
    {
        nint F(string n, bool requerida = true)
        {
            var p = gl.GetProcAddress(n);
            if (p == 0 && n.EndsWith("OES") == false) p = gl.GetProcAddress(n + "OES");
            if (p == 0 && requerida) throw new InvalidOperationException($"falta {n}");
            return p;
        }
        _genBuffers = (delegate* unmanaged<int, int*, void>)F("glGenBuffers");
        _genTextures = (delegate* unmanaged<int, int*, void>)F("glGenTextures");
        _genFramebuffers = (delegate* unmanaged<int, int*, void>)F("glGenFramebuffers", false);
        _genRenderbuffers = (delegate* unmanaged<int, int*, void>)F("glGenRenderbuffers", false);
        _genVertexArrays = (delegate* unmanaged<int, int*, void>)F("glGenVertexArrays", false);
        _deleteBuffers = (delegate* unmanaged<int, int*, void>)F("glDeleteBuffers");
        _deleteTextures = (delegate* unmanaged<int, int*, void>)F("glDeleteTextures");
        _deleteFramebuffers = (delegate* unmanaged<int, int*, void>)F("glDeleteFramebuffers", false);
        _deleteRenderbuffers = (delegate* unmanaged<int, int*, void>)F("glDeleteRenderbuffers", false);
        _deleteVertexArrays = (delegate* unmanaged<int, int*, void>)F("glDeleteVertexArrays", false);
        _bindBuffer = (delegate* unmanaged<int, int, void>)F("glBindBuffer");
        _bindTexture = (delegate* unmanaged<int, int, void>)F("glBindTexture");
        _bindFramebuffer = (delegate* unmanaged<int, int, void>)F("glBindFramebuffer");
        _bindRenderbuffer = (delegate* unmanaged<int, int, void>)F("glBindRenderbuffer", false);
        _bindVertexArray = (delegate* unmanaged<int, void>)F("glBindVertexArray", false);
        _bufferData = (delegate* unmanaged<int, nint, void*, int, void>)F("glBufferData");
        _createShader = (delegate* unmanaged<int, int>)F("glCreateShader");
        _createProgram = (delegate* unmanaged<int>)F("glCreateProgram");
        _shaderSource = (delegate* unmanaged<int, int, byte**, int*, void>)F("glShaderSource");
        _compileShader = (delegate* unmanaged<int, void>)F("glCompileShader");
        _linkProgram = (delegate* unmanaged<int, void>)F("glLinkProgram");
        _useProgram = (delegate* unmanaged<int, void>)F("glUseProgram");
        _deleteShader = (delegate* unmanaged<int, void>)F("glDeleteShader");
        _deleteProgram = (delegate* unmanaged<int, void>)F("glDeleteProgram");
        _getShaderiv = (delegate* unmanaged<int, int, int*, void>)F("glGetShaderiv");
        _getProgramiv = (delegate* unmanaged<int, int, int*, void>)F("glGetProgramiv");
        _getShaderInfoLog = (delegate* unmanaged<int, int, int*, byte*, void>)F("glGetShaderInfoLog");
        _getProgramInfoLog = (delegate* unmanaged<int, int, int*, byte*, void>)F("glGetProgramInfoLog");
        _attachShader = (delegate* unmanaged<int, int, void>)F("glAttachShader");
        _bindAttribLocation = (delegate* unmanaged<int, int, byte*, void>)F("glBindAttribLocation");
        _getUniformLocation = (delegate* unmanaged<int, byte*, int>)F("glGetUniformLocation");
        _uniformMatrix4fv = (delegate* unmanaged<int, int, byte, float*, void>)F("glUniformMatrix4fv");
        _uniform4f = (delegate* unmanaged<int, float, float, float, float, void>)F("glUniform4f");
        _uniform3f = (delegate* unmanaged<int, float, float, float, void>)F("glUniform3f");
        _uniform1f = (delegate* unmanaged<int, float, void>)F("glUniform1f");
        _uniform1i = (delegate* unmanaged<int, int, void>)F("glUniform1i");
        _vertexAttribPointer = (delegate* unmanaged<int, int, int, byte, int, nint, void>)F("glVertexAttribPointer");
        _enableVertexAttribArray = (delegate* unmanaged<int, void>)F("glEnableVertexAttribArray");
        _disableVertexAttribArray = (delegate* unmanaged<int, void>)F("glDisableVertexAttribArray");
        _drawArrays = (delegate* unmanaged<int, int, int, void>)F("glDrawArrays");
        _enable = (delegate* unmanaged<int, void>)F("glEnable");
        _disable = (delegate* unmanaged<int, void>)F("glDisable");
        _clear = (delegate* unmanaged<int, void>)F("glClear");
        _depthFunc = (delegate* unmanaged<int, void>)F("glDepthFunc");
        _activeTexture = (delegate* unmanaged<int, void>)F("glActiveTexture");
        _depthMask = (delegate* unmanaged<byte, void>)F("glDepthMask");
        _clearColor = (delegate* unmanaged<float, float, float, float, void>)F("glClearColor");
        _clearDepth = (delegate* unmanaged<double, void>)F("glClearDepth", false);
        _clearDepthf = (delegate* unmanaged<float, void>)F("glClearDepthf", false);
        _viewport = (delegate* unmanaged<int, int, int, int, void>)F("glViewport");
        _blendFuncSeparate = (delegate* unmanaged<int, int, int, int, void>)F("glBlendFuncSeparate");
        _polygonOffset = (delegate* unmanaged<float, float, void>)F("glPolygonOffset");
        _texParameteri = (delegate* unmanaged<int, int, int, void>)F("glTexParameteri");
        _texImage2D = (delegate* unmanaged<int, int, int, int, int, int, int, int, void*, void>)F("glTexImage2D");
        _pixelStorei = (delegate* unmanaged<int, int, void>)F("glPixelStorei");
        _renderbufferStorageMultisample = (delegate* unmanaged<int, int, int, int, int, void>)F("glRenderbufferStorageMultisample", false);
        _renderbufferStorage = (delegate* unmanaged<int, int, int, int, void>)F("glRenderbufferStorage", false);
        _framebufferRenderbuffer = (delegate* unmanaged<int, int, int, int, void>)F("glFramebufferRenderbuffer", false);
        _checkFramebufferStatus = (delegate* unmanaged<int, int>)F("glCheckFramebufferStatus", false);
        _blitFramebuffer = (delegate* unmanaged<int, int, int, int, int, int, int, int, int, int, void>)F("glBlitFramebuffer", false);
        _getIntegerv = (delegate* unmanaged<int, int*, void>)F("glGetIntegerv");
        var fin = (delegate* unmanaged<void>)F("glFinish");
        _finish = () => fin();
    }

    // ---- sombreadores (GLSL 1.20 / ES 1.00; se traducen a 3.30 core / ES 3.00 si el contexto lo exige) ----
    private const string VsMalla = """
        attribute vec3 aPos;
        attribute vec3 aNor;
        uniform mat4 uMVP;
        varying vec3 vNor;
        varying float vY;
        void main() { vNor = aNor; vY = aPos.y; gl_Position = uMVP * vec4(aPos, 1.0); }
        """;
    private const string FsMalla = """
        uniform vec4 uColor;
        uniform vec3 uLuz;
        uniform float uSombrear;
        uniform float uCorte;
        varying vec3 vNor;
        varying float vY;
        void main() {
            if (uCorte > 0.5 && vY > 1e-4) discard;
            float sh = 1.0;
            if (uSombrear > 0.5) sh = 0.42 + 0.58 * abs(dot(normalize(vNor), uLuz));
            gl_FragColor = vec4(min(uColor.rgb * sh, vec3(1.0)), uColor.a);
        }
        """;
    private const string VsSimple = """
        attribute vec3 aPos;
        attribute vec4 aCol;
        attribute vec2 aUV;
        uniform mat4 uMVP;
        uniform float uPantalla;
        varying vec4 vCol;
        varying vec2 vUV;
        void main() {
            vCol = aCol; vUV = aUV;
            gl_Position = uPantalla > 0.5 ? vec4(aPos.xy, 0.0, 1.0) : uMVP * vec4(aPos, 1.0);
        }
        """;
    private const string FsSimple = """
        uniform sampler2D uTex;
        uniform float uTextura;
        varying vec4 vCol;
        varying vec2 vUV;
        void main() {
            if (uTextura > 0.5) gl_FragColor = texture2D(uTex, vUV).bgra;
            else gl_FragColor = vCol;
        }
        """;

    private int _progMalla, _progSimple;
    private int _uMvpM, _uColor, _uLuz, _uSombrear, _uCorte, _uMvpS, _uPantalla, _uTextura, _uTex;
    private int _vao, _vboMalla, _vboAristas, _vboSimple, _tex;
    private int _versionMalla = -1;

    private static string Traducir(string src, bool fragmento, string cabecera, bool moderno)
    {
        if (moderno)
        {
            src = fragmento
                ? "out vec4 fragColor;\n" + src.Replace("varying", "in").Replace("gl_FragColor", "fragColor").Replace("texture2D", "texture")
                : src.Replace("attribute", "in").Replace("varying", "out");
        }
        return cabecera + "\n" + src;
    }

    private int Compilar(int tipo, string src)
    {
        int sh = _createShader(tipo);
        var bytes = System.Text.Encoding.UTF8.GetBytes(src);
        fixed (byte* p = bytes)
        {
            byte* pp = p;
            int len = bytes.Length;
            _shaderSource(sh, 1, &pp, &len);
        }
        _compileShader(sh);
        int ok;
        _getShaderiv(sh, COMPILE_STATUS, &ok);
        if (ok == 0)
        {
            var log = new byte[4096];
            int n;
            fixed (byte* l = log) _getShaderInfoLog(sh, log.Length, &n, l);
            _deleteShader(sh);
            throw new InvalidOperationException(System.Text.Encoding.UTF8.GetString(log, 0, Math.Max(0, n)));
        }
        return sh;
    }

    private int Programa(string vs, string fs, string[] atributos)
    {
        bool es = GlVersion.Type == GlProfileType.OpenGLES;
        var variantes = es
            ? new[] { ("#version 100\nprecision highp float;", false), ("#version 300 es\nprecision highp float;", true) }
            : new[] { ("#version 120", false), ("#version 330 core", true), ("#version 150", true) };
        string error = "";
        foreach (var (cab, moderno) in variantes)
        {
            try
            {
                int v = Compilar(VERTEX_SHADER, Traducir(vs, false, cab, moderno));
                int f = Compilar(FRAGMENT_SHADER, Traducir(fs, true, cab, moderno));
                int p = _createProgram();
                _attachShader(p, v);
                _attachShader(p, f);
                for (int i = 0; i < atributos.Length; ++i)
                {
                    var b = System.Text.Encoding.ASCII.GetBytes(atributos[i] + "\0");
                    fixed (byte* pb = b) _bindAttribLocation(p, i, pb);
                }
                _linkProgram(p);
                _deleteShader(v);
                _deleteShader(f);
                int ok;
                _getProgramiv(p, LINK_STATUS, &ok);
                if (ok != 0) return p;
                var log = new byte[4096];
                int n;
                fixed (byte* l = log) _getProgramInfoLog(p, log.Length, &n, l);
                error = System.Text.Encoding.UTF8.GetString(log, 0, Math.Max(0, n));
                _deleteProgram(p);
            }
            catch (InvalidOperationException e)
            {
                error = e.Message;
            }
        }
        throw new InvalidOperationException("no compila el sombreador: " + error);
    }

    private int Uniforme(int prog, string nombre)
    {
        var b = System.Text.Encoding.ASCII.GetBytes(nombre + "\0");
        fixed (byte* p = b) return _getUniformLocation(prog, p);
    }

    private int Gen(delegate* unmanaged<int, int*, void> f)
    {
        int id;
        f(1, &id);
        return id;
    }

    protected override void OnOpenGlInit(GlInterface gl)
    {
        try
        {
            Cargar(gl);
            _progMalla = Programa(VsMalla, FsMalla, new[] { "aPos", "aNor" });
            _progSimple = Programa(VsSimple, FsSimple, new[] { "aPos", "aCol", "aUV" });
            _uMvpM = Uniforme(_progMalla, "uMVP");
            _uColor = Uniforme(_progMalla, "uColor");
            _uLuz = Uniforme(_progMalla, "uLuz");
            _uSombrear = Uniforme(_progMalla, "uSombrear");
            _uCorte = Uniforme(_progMalla, "uCorte");
            _uMvpS = Uniforme(_progSimple, "uMVP");
            _uPantalla = Uniforme(_progSimple, "uPantalla");
            _uTextura = Uniforme(_progSimple, "uTextura");
            _uTex = Uniforme(_progSimple, "uTex");
            if (_genVertexArrays != null) _vao = Gen(_genVertexArrays);
            _vboMalla = Gen(_genBuffers);
            _vboAristas = Gen(_genBuffers);
            _vboSimple = Gen(_genBuffers);
            _tex = Gen(_genTextures);
            _versionMalla = -1;
            _versionAbanico = -1;
            _claveMapa = default;
            Inicializado = true;
        }
        catch (Exception e)
        {
            Fallo = true;
            Error = e.Message;
            Dispatcher.UIThread.Post(() => _v.UsarPintor(e.Message));
        }
    }

    protected override void OnOpenGlDeinit(GlInterface gl)
    {
        if (!Inicializado) return;
        LiberarMultimuestreo();
        int b;
        foreach (var id in new[] { _vboMalla, _vboAristas, _vboSimple }) { b = id; _deleteBuffers(1, &b); }
        b = _tex; _deleteTextures(1, &b);
        if (_vao != 0 && _deleteVertexArrays != null) { b = _vao; _deleteVertexArrays(1, &b); }
        _deleteProgram(_progMalla);
        _deleteProgram(_progSimple);
        Inicializado = false;
    }

    protected override void OnOpenGlLost()
    {
        Inicializado = false;
        _fbo = _rbColor = _rbDepth = 0;
        base.OnOpenGlLost();
    }

    // ---- multimuestreo: se dibuja en un búfer propio con 4–8 muestras y se resuelve sobre el de Avalonia ----
    private int _fbo, _rbColor, _rbDepth, _fw, _fh, _muestras;
    private bool _sinMultimuestreo;

    private void LiberarMultimuestreo()
    {
        int b;
        if (_fbo != 0) { b = _fbo; _deleteFramebuffers(1, &b); }
        if (_rbColor != 0) { b = _rbColor; _deleteRenderbuffers(1, &b); }
        if (_rbDepth != 0) { b = _rbDepth; _deleteRenderbuffers(1, &b); }
        _fbo = _rbColor = _rbDepth = 0;
    }

    /// <summary>Búfer de dibujo con multimuestreo del tamaño dado; 0 si no se puede (se dibuja directamente).</summary>
    private int Multimuestreo(int w, int h)
    {
        if (_sinMultimuestreo || _renderbufferStorageMultisample == null || _blitFramebuffer == null || _genRenderbuffers == null)
            return 0;
        if (_fbo != 0 && _fw == w && _fh == h) return _fbo;
        LiberarMultimuestreo();
        int max;
        _getIntegerv(MAX_SAMPLES, &max);
        _muestras = Math.Clamp(max, 0, 8);
        if (_muestras < 2)
        {
            _sinMultimuestreo = true;
            return 0;
        }
        _fbo = Gen(_genFramebuffers);
        _rbColor = Gen(_genRenderbuffers);
        _rbDepth = Gen(_genRenderbuffers);
        _bindFramebuffer(FRAMEBUFFER, _fbo);
        _bindRenderbuffer(RENDERBUFFER, _rbColor);
        _renderbufferStorageMultisample(RENDERBUFFER, _muestras, RGBA8, w, h);
        _framebufferRenderbuffer(FRAMEBUFFER, COLOR_ATTACHMENT0, RENDERBUFFER, _rbColor);
        _bindRenderbuffer(RENDERBUFFER, _rbDepth);
        _renderbufferStorageMultisample(RENDERBUFFER, _muestras, DEPTH_COMPONENT24, w, h);
        _framebufferRenderbuffer(FRAMEBUFFER, DEPTH_ATTACHMENT, RENDERBUFFER, _rbDepth);
        if (_checkFramebufferStatus(FRAMEBUFFER) != FRAMEBUFFER_COMPLETE)
        {
            LiberarMultimuestreo();
            _sinMultimuestreo = true;
            return 0;
        }
        (_fw, _fh) = (w, h);
        return _fbo;
    }

    // ---- datos dinámicos: abanico láser y mapa térmico ----
    private int _versionAbanico = -1, _verticesAbanico;
    private float[] _simple = Array.Empty<float>();
    private (ResultadoTermico?, int, Campo, string) _claveMapa;
    private bool _hayMapa;

    private void Subir(int vbo, float[] datos, int uso)
    {
        _bindBuffer(ARRAY_BUFFER, vbo);
        fixed (float* p = datos) _bufferData(ARRAY_BUFFER, datos.Length * sizeof(float), datos.Length > 0 ? p : null, uso);
    }

    /// <summary>
    /// Búfer de la geometría «simple» (9 floats por vértice: posición, color RGBA, UV): fondo (4 vértices), mapa
    /// térmico (4) y abanico (6 por tramo).
    /// </summary>
    private void PrepararSimple()
    {
        var term = _v.Termico;
        bool hayMapa = term != null && term.Instantaneas.Count > 0;
        var o = _v.Optica;
        if (_versionAbanico == _v.VersionAbanico && hayMapa == _hayMapa && _simple.Length > 0 && !_cambioFondo && MismoMapaGeom(term))
            return;
        _versionAbanico = _v.VersionAbanico;
        _hayMapa = hayMapa;
        _cambioFondo = false;
        _geomMapa = term;
        var lista = new List<float>(1024);
        void V(double x, double y, double z, Color c, double a, double u = 0, double t = 0)
        {
            lista.Add((float)x); lista.Add((float)y); lista.Add((float)z);
            lista.Add(c.R / 255f); lista.Add(c.G / 255f); lista.Add(c.B / 255f); lista.Add((float)a);
            lista.Add((float)u); lista.Add((float)t);
        }
        // Fondo degradado en coordenadas de pantalla (tira de 4 vértices).
        Color arriba = _v.FondoArriba, abajo = _v.FondoAbajo;
        V(-1, 1, 0, arriba, 1); V(1, 1, 0, arriba, 1); V(-1, -1, 0, abajo, 1); V(1, -1, 0, abajo, 1);
        // Mapa térmico en el plano y = 0 (tira de 4 vértices; fila 0 de la textura arriba).
        if (hayMapa)
        {
            double ztop = term!.Z0 + term.Nz * term.Dx, xr = term.X0 + term.Nx * term.Dx;
            V(term.X0, 0, ztop, Colors.White, 1, 0, 0); V(xr, 0, ztop, Colors.White, 1, 1, 0);
            V(term.X0, 0, term.Z0, Colors.White, 1, 0, 1); V(xr, 0, term.Z0, Colors.White, 1, 1, 1);
        }
        else for (int i = 0; i < 4; ++i) V(0, 0, 0, Colors.Transparent, 0);
        // Abanico láser: dos triángulos por tramo.
        int n0 = lista.Count / 9;
        if (o != null)
            foreach (var t in Abanico.Tramos(o, 0.5))
            {
                var c = Estilo.Haz(t.Pantalla);
                foreach (var p in new[] { t.A, t.B, t.C, t.A, t.C, t.D }) V(p.X, 0, p.Y, c, t.Opacidad);
            }
        _verticesAbanico = lista.Count / 9 - n0;
        _simple = lista.ToArray();
        Subir(_vboSimple, _simple, DYNAMIC_DRAW);
    }

    private ResultadoTermico? _geomMapa;
    private bool _cambioFondo;
    private (Color, Color) _fondo;
    private bool MismoMapaGeom(ResultadoTermico? t) => ReferenceEquals(t, _geomMapa);

    private void SubirMapa()
    {
        var term = _v.Termico;
        if (term == null || term.Instantaneas.Count == 0) return;
        var clave = (term, _v.Instantanea, _v.Campo, _v.Capa);
        if (_claveMapa == clave) return;
        _claveMapa = clave;
        var bmp = _v.Mapa.Generar(term, _v.Instantanea, _v.Campo, _v.Capa);
        int w = bmp.PixelSize.Width, h = bmp.PixelSize.Height;
        var px = new int[w * h];
        using (var fb = bmp.Lock())
            for (int r = 0; r < h; ++r)
                Marshal.Copy(fb.Address + r * fb.RowBytes, px, r * w, w);
        _bindTexture(TEXTURE_2D, _tex);
        _pixelStorei(UNPACK_ALIGNMENT, 4);
        _texParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, NEAREST);
        _texParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, NEAREST);
        _texParameteri(TEXTURE_2D, TEXTURE_WRAP_S, CLAMP_TO_EDGE);
        _texParameteri(TEXTURE_2D, TEXTURE_WRAP_T, CLAMP_TO_EDGE);
        fixed (int* p = px) _texImage2D(TEXTURE_2D, 0, RGBA, w, h, 0, RGBA, UNSIGNED_BYTE, p);
    }

    // ---- dibujo ----
    private void AtributosMalla()
    {
        _bindBuffer(ARRAY_BUFFER, _vboMalla);
        _enableVertexAttribArray(0);
        _enableVertexAttribArray(1);
        _vertexAttribPointer(0, 3, FLOAT, 0, 24, 0);
        _vertexAttribPointer(1, 3, FLOAT, 0, 24, 12);
        _disableVertexAttribArray(2);
    }

    private void AtributosSimple()
    {
        _bindBuffer(ARRAY_BUFFER, _vboSimple);
        _enableVertexAttribArray(0);
        _enableVertexAttribArray(1);
        _enableVertexAttribArray(2);
        _vertexAttribPointer(0, 3, FLOAT, 0, 36, 0);
        _vertexAttribPointer(1, 4, FLOAT, 0, 36, 12);
        _vertexAttribPointer(2, 2, FLOAT, 0, 36, 28);
    }

    private void Mezcla(bool premultiplicado)
    {
        _enable(BLEND);
        // El alfa del destino se deja en 1: la imagen que se compone con el resto de la ventana es opaca.
        _blendFuncSeparate(premultiplicado ? ONE : SRC_ALPHA, ONE_MINUS_SRC_ALPHA, ZERO, ONE);
    }

    protected override void OnOpenGlRender(GlInterface gl, int fb)
    {
        if (!Inicializado) return;
        long t0 = System.Diagnostics.Stopwatch.GetTimestamp();
        double escala = TopLevel.GetTopLevel(this)?.RenderScaling ?? 1;
        int w = Math.Max(1, (int)Math.Round(Bounds.Width * escala)), h = Math.Max(1, (int)Math.Round(Bounds.Height * escala));
        int destino = Multimuestreo(w, h);
        _bindFramebuffer(FRAMEBUFFER, destino != 0 ? destino : fb);
        _viewport(0, 0, w, h);
        _disable(SCISSOR_TEST);
        _disable(CULL_FACE);
        if (_vao != 0) _bindVertexArray(_vao);

        var fondo = (_v.FondoArriba, _v.FondoAbajo);
        if (fondo != _fondo) { _fondo = fondo; _cambioFondo = true; }
        _clearColor(_v.FondoArriba.R / 255f, _v.FondoArriba.G / 255f, _v.FondoArriba.B / 255f, 1);
        if (_clearDepth != null) _clearDepth(1.0); else if (_clearDepthf != null) _clearDepthf(1f);
        _depthMask(1);
        _clear(COLOR_BUFFER_BIT | DEPTH_BUFFER_BIT);

        PrepararSimple();
        var mvp = _v.MatrizRecorte();

        // Fondo.
        _useProgram(_progSimple);
        fixed (float* m = mvp) _uniformMatrix4fv(_uMvpS, 1, 0, m);
        _uniform1i(_uTex, 0);
        _uniform1f(_uTextura, 0);
        _uniform1f(_uPantalla, 1);
        AtributosSimple();
        _disable(DEPTH_TEST);
        _disable(BLEND);
        _drawArrays(TRIANGLE_STRIP, 0, 4);

        var d = _v.Diseno;
        if (d != null && d.Solidos.Count > 0 && _v.MallaRangos.Length == d.Solidos.Count)
        {
            if (_versionMalla != _v.VersionMalla)
            {
                Subir(_vboMalla, _v.MallaVertices, STATIC_DRAW);
                Subir(_vboAristas, _v.AristasVertices, STATIC_DRAW);
                _versionMalla = _v.VersionMalla;
            }
            DibujarEscena(d, mvp);
        }

        if (destino != 0)
        {
            _bindFramebuffer(READ_FRAMEBUFFER, destino);
            _bindFramebuffer(DRAW_FRAMEBUFFER, fb);
            _blitFramebuffer(0, 0, w, h, 0, 0, w, h, COLOR_BUFFER_BIT, NEAREST);
            _bindFramebuffer(FRAMEBUFFER, fb);
        }
        if (Vista3D.Traza)
        {
            _finish?.Invoke();
            _v.AnotarFotograma(System.Diagnostics.Stopwatch.GetElapsedTime(t0).TotalMilliseconds);
        }
    }

    private Action? _finish;

    private void DibujarEscena(Diseno d, float[] mvp)
    {
        int n = d.Solidos.Count;
        var apar = new (Color c, double a)[n];
        for (int i = 0; i < n; ++i) apar[i] = _v.Apariencia(d.Solidos[i]);
        var luz = _v.Luz();

        _enable(DEPTH_TEST);
        _depthFunc(LEQUAL);

        // 1) Piezas opacas, escribiendo la profundidad. El desplazamiento deja ver las aristas sobre las caras.
        _useProgram(_progMalla);
        fixed (float* m = mvp) _uniformMatrix4fv(_uMvpM, 1, 0, m);
        _uniform3f(_uLuz, (float)luz.X, (float)luz.Y, (float)luz.Z);
        _uniform1f(_uSombrear, 1);
        _uniform1f(_uCorte, _v.Corte ? 1 : 0);
        AtributosMalla();
        _enable(POLYGON_OFFSET_FILL);
        _polygonOffset(1f, 1f);
        _disable(BLEND);
        _depthMask(1);
        for (int i = 0; i < n; ++i)
        {
            if (apar[i].a < 0.99) continue;
            var (ini, cnt) = _v.MallaRangos[i];
            if (cnt == 0) continue;
            PonerColor(apar[i].c, 1);
            _drawArrays(TRIANGLES, ini, cnt);
        }

        // 2) Mapa térmico y abanico láser (translúcidos, en el plano y = 0).
        _depthMask(0);
        _useProgram(_progSimple);
        _uniform1f(_uPantalla, 0);
        AtributosSimple();
        if (_hayMapa)
        {
            SubirMapa();
            _activeTexture(TEXTURE0);
            _bindTexture(TEXTURE_2D, _tex);
            _uniform1f(_uTextura, 1);
            Mezcla(true);
            _drawArrays(TRIANGLE_STRIP, 4, 4);
            _uniform1f(_uTextura, 0);
        }
        if (_verticesAbanico > 0)
        {
            Mezcla(false);
            _drawArrays(TRIANGLES, 8, _verticesAbanico);
        }

        // 3) Piezas translúcidas, de atrás adelante, sin escribir la profundidad.
        _useProgram(_progMalla);
        AtributosMalla();
        Mezcla(false);
        var transl = Enumerable.Range(0, n).Where(i => apar[i].a < 0.99 && apar[i].a > 0.005 && _v.MallaRangos[i].cuenta > 0)
            .OrderByDescending(i => _v.ProfundidadVista((d.Solidos[i].Min + d.Solidos[i].Max) * 0.5));
        foreach (var i in transl)
        {
            PonerColor(apar[i].c, apar[i].a);
            var (ini, cnt) = _v.MallaRangos[i];
            _drawArrays(TRIANGLES, ini, cnt);
        }
        _disable(POLYGON_OFFSET_FILL);

        // 4) Aristas: más marcadas en las piezas resaltadas.
        _bindBuffer(ARRAY_BUFFER, _vboAristas);
        _vertexAttribPointer(0, 3, FLOAT, 0, 12, 0);
        _disableVertexAttribArray(1);
        _uniform1f(_uSombrear, 0);
        var arista = Estilo.Aristas(_v);
        for (int pasada = 0; pasada < 2; ++pasada)
        {
            bool resaltadas = pasada == 1;
            PonerColor(arista, arista.A / 255.0 * (resaltadas ? 1 : 0.25));
            for (int i = 0; i < n; ++i)
            {
                if (_v.Resaltada(d.Solidos[i]) != resaltadas) continue;
                var (ini, cnt) = _v.AristasRangos[i];
                if (cnt > 0) _drawArrays(LINES, ini, cnt);
            }
        }
        _depthMask(1);
        _disable(BLEND);
    }

    private void PonerColor(Color c, double a) => _uniform4f(_uColor, c.R / 255f, c.G / 255f, c.B / 255f, (float)a);
}
