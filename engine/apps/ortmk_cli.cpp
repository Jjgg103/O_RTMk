// O_RTMk — línea de órdenes del motor del refractómetro. Ver docs/guia_tecnica.pdf.
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "ortmk/Analysis.hpp"
#include "ortmk/Design.hpp"
#include "ortmk/LaserOptics.hpp"
#include "ortmk/Thermal.hpp"
#include "ortmk/Instrument.hpp"
#include "ortmk/InstrumentBudget.hpp"
#include "ortmk/Cell.hpp"
#include "ortmk/Pressure.hpp"
#include "ortmk/Json.hpp"
#include "ortmk/Optics.hpp"
#include "ortmk/Raytrace.hpp"
#include "ortmk/Sample.hpp"
#include "ortmk/Simulator.hpp"

using namespace ortmk;

namespace {

const char* kUsage = R"(O_RTMk — motor físico del refractómetro de ángulo crítico

Uso: ortmk <orden> [opciones]

Órdenes:
  diseno         Diseño óptico de primer orden (β, eje, focal, prisma, lente).
                 --nmin 1.30 --nmax 1.54 --vidrio N-SF11 --sensor TCD1304
                 --centro-nm 589.3 --relleno 0.9 --ancho 20 [--salida instrumento.json]
  config         Imprime el instrumento (JSON) que se está usando.
  indice         Índice de una muestra o un vidrio.  --muestra S | --vidrio V  [--T 20] [--lambda 589.3]
  simular        Perfiles simulados (CSV: píxel, muestra, referencia, oscuridad, cociente ideal).
                 --muestra S [--T 20] [--Tp T] [--sin-ruido] [--semilla 1] [--salida perfil.csv]
  medir          Simula la adquisición y la analiza.  --muestra S [--T] [--Tp] [--metodo M] [--atc A]
  analizar       Analiza perfiles medidos (CSV).  --perfil m.csv --referencia r.csv [--oscuridad d.csv]
                 [--T 20] [--Tp T] [--metodo M] [--atc A]
  calibrar       Calibración con patrones.
                 Simulada: [--patrones agua,sacarosa:40,n:1.51] [--error-p0 2.5] [--error-beta 0.03]
                           [--error-focal 0.003] [--semilla 1]
                 Real:     --patrones-json patrones.json
                 [--metodo M] [--parametros pixel_eje,focal_mm,beta_deg] [--salida calibrado.json]
  barrido        Error de medida en todo el rango.  [--desde 1.31 --hasta 1.53 --pasos 23] [--salida b.csv]
  repetibilidad  Desviación típica de N medidas con ruido.  --muestra S [--repeticiones 30]
  temperatura    Compensación de temperatura.  --muestra S [--desde 10 --hasta 40 --pasos 7]
  geometria      Disposición de piezas y rayos para el CAD.  [--salida ../cad/geometria.json]

Modelos caseros definidos en el CAD (--diseno diseno.json, exportado de FreeCAD):
  optica         Abanico láser, perfil en la pantalla y borde.  --muestra S [--T 20] [--Tp T]
                 [--rayos 4001] [--dibujar 41]
  regla          Lectura de la regla → n, nD20, °Brix.  --posicion s_mm --T T
                 [--agua s_mm --T-agua T]  [--patron S --posicion-patron s_mm --T-patron T]
  detector       Sensor de línea: Monte Carlo del borde.  --muestra S [--T 20] [--Tp T]
                 Con un diseño de tipo «instrumento» (M3): LED, prisma, lente y TCD1304 de luz reflejada,
                 [--metodo modelo|gradiente|umbral] [--lecturas 16] [--ensayos 100]; da también n ± σ
                 [--ensayos 200] [--semilla 12345] [--perfiles] [--moteado-fijo] [--lecturas 16]
  incertidumbre  Presupuesto de incertidumbre.  --muestra S [--T 22] [--gradiente 0.5]
                 Sin --diseno: instrumento de referencia (M3) [--config i.json] [--T 20] [--gradiente 0.1]
                 [--termometro 0.1] [--desfase-prisma 0.1] [--tolerancia-nm 2] [--patrones agua,sacarosa:40,n:1.51]
                 [--metodo modelo] [--calibraciones 12] [--lecturas 1] [--u-patrones 0]
  muestras       Catálogo de muestras (JSON).
  termico        Simulación térmica transitoria.  [--escenario e.json] [--muestra S] [--aire-K-W k] [--sin-electronica]
                 [--T-amb 22] [--T-muestra 8] [--HR 0.5] [--duracion 600] [--paso 0.5]
                 [--malla 0.4] [--placa aluminio] [--pasta] [--tapa] [--termometro-en muestra]
                 [--absorcion 0] [--sin-control] [--sin-mejillas] [--sin-anclajes] [--consigna 20] [--sin-instantaneas] [--salida r.json]
  materiales     Catálogo de materiales térmicos (JSON).
  celda          Celda de cilindros concéntricos (M3 ultra).  --celda celda.json [--escenario e.json]
                 [--muestra S] [--T-amb 28] [--T-muestra 8] [--duracion 900] [--paso 0.25] [--sin-eventos]
                 [--json] [--salida r.json] [--sin-instantaneas]

Presión en «incertidumbre»: [--barometro] (sensor ambiental BME280) [--variacion-presion 10] [--variacion-T-aire 3]
                 [--celda-cerrada --sobrepresion hPa --sensor-presion 5] [--sin-presion]

Opciones comunes:
  --config instrumento.json   instrumento (por defecto: diseño de referencia)
  --calibrado archivo.json    instrumento calibrado para el análisis (por defecto: --config)
  --json                      salida en JSON
  --metodo gradiente|umbral|modelo   (por defecto: gradiente)
  --atc agua|ninguna                 (por defecto: agua)
  --suavizado 0                      σ del suavizado del borde en píxeles (0: automático)

Muestras (S): aire, agua, sacarosa:<°Bx>[:k], n:<nD>[:V[:dn/dT[:k]]]
)";

struct Args {
    std::string command;
    std::map<std::string, std::string> opt;
    bool has(const std::string& k) const { return opt.count(k) > 0; }
    std::string str(const std::string& k, const std::string& def = "") const {
        auto it = opt.find(k);
        return it == opt.end() ? def : it->second;
    }
    double num(const std::string& k, double def) const {
        auto it = opt.find(k);
        if (it == opt.end()) return def;
        try {
            return std::stod(it->second);
        } catch (...) {
            throw std::runtime_error("--" + k + ": se esperaba un número, no «" + it->second + "»");
        }
    }
};

Args parseArgs(int argc, char** argv) {
    Args a;
    if (argc < 2) return a;
    a.command = argv[1];
    for (int i = 2; i < argc; ++i) {
        std::string k = argv[i];
        if (k.rfind("--", 0) != 0) throw std::runtime_error("argumento inesperado «" + k + "»");
        k = k.substr(2);
        if (i + 1 < argc && std::string(argv[i + 1]).rfind("--", 0) != 0) a.opt[k] = argv[++i];
        else a.opt[k] = "";
    }
    return a;
}

Instrument loadInstrument(const std::string& path) {
    json::Value v = json::parseFile(path);
    if (const auto* inner = v.find("instrumento")) return Instrument::fromJson(*inner);  // resultado de «calibrar»
    return Instrument::fromJson(v);
}

std::string fmt(const char* f, double x) {
    char b[64];
    std::snprintf(b, sizeof b, f, x);
    return b;
}

void writeText(const std::string& path, const std::string& text) {
    std::ofstream out(path);
    if (!out) throw std::runtime_error("no se pudo escribir «" + path + "»");
    out << text;
}

Profile readProfile(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("no se pudo abrir «" + path + "»");
    Profile p;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        for (char& c : line)
            if (c == ';' || c == '\t') c = ',';
        std::stringstream ss(line);
        std::string tok, lastTok;
        while (std::getline(ss, tok, ',')) lastTok = tok;
        try {
            std::size_t used = 0;
            const double v = std::stod(lastTok, &used);
            p.adu.push_back(v);
        } catch (...) {
            // cabecera u otra línea no numérica
        }
    }
    if (p.adu.size() < 8) throw std::runtime_error("«" + path + "»: perfil vacío o demasiado corto");
    return p;
}

std::string profileCsv(const Profile& p) {
    std::ostringstream o;
    o << "pixel,adu\n";
    for (std::size_t i = 0; i < p.adu.size(); ++i) o << i << ',' << p.adu[i] << '\n';
    return o.str();
}

AnalysisOptions analysisOptions(const Args& a) {
    AnalysisOptions o;
    if (a.has("metodo")) o.method = parseEdgeMethod(a.str("metodo"));
    if (a.has("atc")) o.atc = parseAtc(a.str("atc"));
    o.smooth_px = a.num("suavizado", o.smooth_px);
    o.model_window_px = static_cast<int>(a.num("ventana", 0));
    o.model_abbe = a.num("abbe-modelo", o.model_abbe);
    return o;
}

Conditions conditions(const Args& a) {
    Conditions c;
    c.sample_T_C = a.num("T", 20.0);
    c.prism_T_C = a.num("Tp", c.sample_T_C);
    return c;
}

SamplePtr g_sample;  // muestra de la simulación, para traducir nD20 a su magnitud (concentración, humedad…)

void printReading(const Reading& r, double n_true) {
    if (!r.ok) {
        std::cout << "  medida fallida: " << r.message << "\n";
        return;
    }
    std::cout << "  método           " << edgeMethodName(r.method) << "\n"
              << "  borde            " << fmt("%.3f", r.edge_px) << " px   (anchura 10–90 % " << fmt("%.0f", r.width_px)
              << " px, contraste " << fmt("%.3f", r.contrast) << ")\n"
              << "  ángulo crítico   " << fmt("%.5f", r.theta_c_deg) << " °\n"
              << "  n(T = " << fmt("%.2f", r.sample_T_C) << " °C)    " << fmt("%.6f", r.n_T) << "\n"
              << "  nD20 (ATC " << atcName(r.atc) << ")  " << fmt("%.6f", r.n_20) << "\n"
              << "  Brix (ICUMSA)    " << (std::isfinite(r.brix) ? fmt("%.3f", r.brix) + " °Bx" : std::string("fuera de tabla")) << "\n";
    if (g_sample && !dynamic_cast<const SucroseSample*>(g_sample.get()) && !g_sample->quantityName().empty()) {
        double q = 0;
        std::cout << "  " << g_sample->quantityName() << "  "
                  << (g_sample->quantityFromIndex20(r.n_20, q) ? fmt("%.2f", q) : std::string("fuera de tabla")) << "  (con la ATC del agua)\n";
    }
    std::cout << "  resolución       " << fmt("%.2e", r.dn_dpx) << " por píxel\n";
    if (std::isfinite(n_true)) std::cout << "  n verdadero      " << fmt("%.6f", n_true) << "   error " << fmt("%+.2e", r.n_T - n_true) << "\n";
}

// ---- órdenes ------------------------------------------------------------------------------
int cmdDesign(const Args& a) {
    DesignRequest r;
    r.n_min = a.num("nmin", r.n_min);
    r.n_max = a.num("nmax", r.n_max);
    r.glass = a.str("vidrio", r.glass);
    r.sensor = a.str("sensor", r.sensor);
    r.center_nm = a.num("centro-nm", r.center_nm);
    r.fill = a.num("relleno", r.fill);
    r.top_width_mm = a.num("ancho", r.top_width_mm);
    const Instrument in = designInstrument(r);
    const double l0 = in.lambda0_um();
    const auto vig = checkVignetting(in, l0, 20.0);
    const auto [s1, s2] = in.sensorRange(l0, 20.0);
    if (a.has("salida")) writeText(a.str("salida"), json::dump(in.toJson()) + "\n");
    if (a.has("json")) {
        json::Value v = json::Value::object();
        v["instrumento"] = in.toJson();
        v["n_prisma"] = in.prismIndex(l0, 20);
        v["rango_sensor"] = json::Value::array(std::vector<double>{s1, s2});
        v["dn_por_px_centro"] = in.indexPerPixel(0.5 * (r.n_min + r.n_max), l0, 20);
        v["vineteo"] = vig.toJson();
        std::cout << json::dump(v) << "\n";
        return 0;
    }
    std::cout << "Diseño O_RTMk (" << in.prism.glass << ", " << in.sensor.model << ", " << r.center_nm << " nm)\n"
              << "  n del prisma          " << fmt("%.6f", in.prismIndex(l0, 20)) << "\n"
              << "  β                     " << fmt("%.4f", in.prism.beta_deg) << " °\n"
              << "  eje de la lente ψa    " << fmt("%.4f", in.lens.axis_deg) << " °\n"
              << "  focal                 " << fmt("%.2f", in.lens.focal_mm) << " mm\n"
              << "  apertura de la lente  " << fmt("%.1f", in.lens.aperture_mm) << " mm\n"
              << "  prisma (W × h × e)    " << fmt("%.1f", in.prism.top_width_mm) << " × " << fmt("%.2f", in.prism.height_mm)
              << " × " << fmt("%.1f", in.prism.depth_mm) << " mm\n"
              << "  rango del sensor      " << fmt("%.5f", s1) << " – " << fmt("%.5f", s2) << "\n"
              << "  resolución (centro)   " << fmt("%.2e", in.indexPerPixel(0.5 * (r.n_min + r.n_max), l0, 20)) << " por píxel\n"
              << "  viñeteo               peor fracción útil " << fmt("%.2f", vig.worst_fraction)
              << ", trazado − analítico " << fmt("%.1e", vig.max_pixel_error) << " px\n";
    if (a.has("salida")) std::cout << "  guardado en " << a.str("salida") << "\n";
    return 0;
}

int cmdIndex(const Args& a, const Instrument&) {
    const double T = a.num("T", 20.0);
    const double l = a.num("lambda", 589.3) * 1e-3;
    if (a.has("vidrio")) {
        const Glass& g = glassByName(a.str("vidrio"));
        const double n = g.index(l, T);
        if (a.has("json")) {
            json::Value v = json::Value::object();
            v["vidrio"] = g.name;
            v["n"] = n;
            v["nd"] = g.nd();
            v["vd"] = g.abbe();
            std::cout << json::dump(v) << "\n";
        } else {
            std::cout << g.name << ": n(" << l * 1e3 << " nm) = " << fmt("%.6f", n) << "   nd = " << fmt("%.5f", g.nd())
                      << "   vd = " << fmt("%.2f", g.abbe()) << "\n";
        }
        return 0;
    }
    const SamplePtr s = makeSample(a.str("muestra", "agua"));
    const auto n = s->index(l, T);
    if (a.has("json")) {
        json::Value v = json::Value::object();
        v["muestra"] = s->describe();
        v["n"] = n.real();
        v["k"] = n.imag();
        v["T_C"] = T;
        v["lambda_nm"] = l * 1e3;
        std::cout << json::dump(v) << "\n";
    } else {
        std::cout << s->describe() << ": n(" << l * 1e3 << " nm, " << T << " °C) = " << fmt("%.6f", n.real());
        if (n.imag() > 0) std::cout << " + " << fmt("%.3g", n.imag()) << "i";
        std::cout << "\n";
    }
    return 0;
}

int cmdSimulate(const Args& a, const Instrument& in) {
    const SamplePtr s = makeSample(a.str("muestra", "agua"));
    const Conditions c = conditions(a);
    Simulator sim(in);
    std::mt19937_64 rng(static_cast<unsigned long>(a.num("semilla", 1)));
    AcquireOptions o;
    o.noise = !a.has("sin-ruido");
    const Profile P = sim.acquire(*s, c, o, rng), R = sim.acquire(AirSample{}, c, o, rng), D = sim.dark(o, rng);
    const auto ideal = sim.idealRatio(*s, c);
    std::ostringstream csv;
    csv << "# O_RTMk: " << s->describe() << ", T = " << c.sample_T_C << " °C, Tp = " << c.prism_T_C << " °C\n";
    csv << "pixel,muestra,referencia,oscuridad,cociente_ideal\n";
    for (int i = 0; i < in.sensor.pixels; ++i)
        csv << i << ',' << P.adu[i] << ',' << R.adu[i] << ',' << D.adu[i] << ',' << ideal[i] << '\n';
    if (a.has("salida")) {
        writeText(a.str("salida"), csv.str());
        const std::string base = a.str("salida");
        const auto stem = base.substr(0, base.rfind('.'));
        writeText(stem + "_muestra.csv", profileCsv(P));
        writeText(stem + "_referencia.csv", profileCsv(R));
        writeText(stem + "_oscuridad.csv", profileCsv(D));
        std::cerr << "perfiles en " << base << " y " << stem << "_{muestra,referencia,oscuridad}.csv\n";
    } else {
        std::cout << csv.str();
    }
    return 0;
}

int cmdMeasure(const Args& a, const Instrument& in, const Instrument& cal) {
    const SamplePtr s = makeSample(a.str("muestra", "agua"));
    const Conditions c = conditions(a);
    const AnalysisOptions o = analysisOptions(a);
    Simulator sim(in);
    std::mt19937_64 rng(static_cast<unsigned long>(a.num("semilla", 1)));
    AcquireOptions ao;
    ao.noise = !a.has("sin-ruido");
    const Profile P = sim.acquire(*s, c, ao, rng), R = sim.acquire(AirSample{}, c, ao, rng), D = sim.dark(ao, rng);
    const Reading r = Refractometer(cal).analyze(P, R, D, c, o);
    const double n_true = s->index(in.lambda0_um(), c.sample_T_C).real();
    if (a.has("json")) {
        json::Value v = r.toJson();
        v["muestra"] = s->describe();
        v["n_verdadero_T"] = n_true;
        v["error"] = r.n_T - n_true;
        double q = 0;
        if (!s->quantityName().empty() && s->quantityFromIndex20(r.n_20, q)) {
            v["magnitud"] = s->quantityName();
            v["valor"] = q;
        }
        std::cout << json::dump(v) << "\n";
    } else {
        std::cout << "Medida simulada: " << s->describe() << "\n";
        g_sample = s;
        printReading(r, n_true);
    }
    return r.ok ? 0 : 2;
}

int cmdAnalyze(const Args& a, const Instrument& cal) {
    if (!a.has("perfil") || !a.has("referencia")) throw std::runtime_error("analizar: faltan --perfil y --referencia");
    const Profile P = readProfile(a.str("perfil")), R = readProfile(a.str("referencia"));
    const Profile D = a.has("oscuridad") ? readProfile(a.str("oscuridad")) : Profile{};
    if (static_cast<int>(P.adu.size()) != cal.sensor.pixels)
        throw std::runtime_error("el perfil tiene " + std::to_string(P.adu.size()) + " píxeles y el sensor " + std::to_string(cal.sensor.pixels));
    const Reading r = Refractometer(cal).analyze(P, R, D, conditions(a), analysisOptions(a));
    if (a.has("json")) std::cout << json::dump(r.toJson()) << "\n";
    else {
        std::cout << "Análisis de " << a.str("perfil") << "\n";
        printReading(r, std::nan(""));
    }
    return r.ok ? 0 : 2;
}

std::vector<std::string> splitList(const std::string& s) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    for (std::string t; std::getline(ss, t, ',');)
        if (!t.empty()) out.push_back(t);
    return out;
}

int cmdCalibrate(const Args& a, const Instrument& nominal) {
    const AnalysisOptions o = analysisOptions(a);
    std::vector<Standard> std_;
    Instrument real = nominal;
    const bool simulated = !a.has("patrones-json");
    if (simulated) {
        real.sensor.center_px = nominal.sensor.p0() + a.num("error-p0", 2.5);
        real.prism.beta_deg = nominal.prism.beta_deg + a.num("error-beta", 0.03);
        real.lens.focal_mm = nominal.lens.focal_mm * (1.0 + a.num("error-focal", 0.003));
        Simulator sim(real);
        std::mt19937_64 rng(static_cast<unsigned long>(a.num("semilla", 1)));
        AcquireOptions ao;
        ao.noise = !a.has("sin-ruido");
        const double T = a.num("T", 20.0);
        for (const auto& spec : splitList(a.str("patrones", "agua,sacarosa:40,n:1.51"))) {
            Standard s;
            s.sample = makeSample(spec);
            s.conditions = {T, a.num("Tp", T)};
            s.profile = sim.acquire(*s.sample, s.conditions, ao, rng);
            s.reference = sim.acquire(AirSample{}, s.conditions, ao, rng);
            s.dark = sim.dark(ao, rng);
            std_.push_back(std::move(s));
        }
    } else {
        // [{"muestra": "agua", "T": 20, "Tp": 20, "perfil": "...", "referencia": "...", "oscuridad": "..."}]
        const json::Value list = json::parseFile(a.str("patrones-json"));
        for (const auto& e : list.items()) {
            Standard s;
            s.sample = makeSample(e.getString("muestra", "agua"));
            s.conditions.sample_T_C = e.get("T", 20.0);
            s.conditions.prism_T_C = e.get("Tp", s.conditions.sample_T_C);
            s.profile = readProfile(e.getString("perfil", ""));
            s.reference = readProfile(e.getString("referencia", ""));
            if (!e.getString("oscuridad", "").empty()) s.dark = readProfile(e.getString("oscuridad", ""));
            std_.push_back(std::move(s));
        }
    }
    const CalibrationResult res = calibrate(nominal, std_, o, splitList(a.str("parametros", "")));
    if (a.has("salida")) writeText(a.str("salida"), json::dump(res.toJson()) + "\n");

    // Validación (solo en simulación): muestras que no se usaron como patrones.
    json::Value val = json::Value::array();
    if (simulated) {
        Simulator sim(real);
        std::mt19937_64 rng(static_cast<unsigned long>(a.num("semilla", 1)) + 1000);
        AcquireOptions ao;
        ao.noise = !a.has("sin-ruido");
        const Refractometer before(nominal), after(res.instrument);
        for (const char* spec : {"sacarosa:10", "sacarosa:25", "sacarosa:60", "n:1.32", "n:1.46", "n:1.53"}) {
            const SamplePtr s = makeSample(spec);
            const Conditions c{20, 20};
            const Profile P = sim.acquire(*s, c, ao, rng), R = sim.acquire(AirSample{}, c, ao, rng), D = sim.dark(ao, rng);
            const double nt = s->index(real.lambda0_um(), 20).real();
            json::Value e = json::Value::object();
            e["muestra"] = s->spec();
            e["n"] = nt;
            e["error_sin_calibrar"] = before.analyze(P, R, D, c, o).n_T - nt;
            e["error_calibrado"] = after.analyze(P, R, D, c, o).n_T - nt;
            val.push(e);
        }
    }
    if (a.has("json")) {
        json::Value v = res.toJson();
        if (simulated) v["validacion"] = val;
        std::cout << json::dump(v) << "\n";
        return 0;
    }
    std::cout << "Calibración (" << edgeMethodName(res.method) << ", " << std_.size() << " patrones, " << res.iterations
              << " iteraciones)\n  parámetros ajustados:";
    for (const auto& p : res.parameters) std::cout << " " << p;
    std::cout << "\n  píxel del eje " << fmt("%.3f", res.instrument.sensor.p0()) << "   focal " << fmt("%.4f", res.instrument.lens.focal_mm)
              << " mm   β " << fmt("%.5f", res.instrument.prism.beta_deg) << " °\n";
    if (simulated)
        std::cout << "  (instrumento «real» simulado: píxel " << fmt("%.3f", real.sensor.p0()) << ", focal " << fmt("%.4f", real.lens.focal_mm)
                  << " mm, β " << fmt("%.5f", real.prism.beta_deg) << " °)\n";
    std::cout << "  patrón                         error antes    error después\n";
    for (std::size_t i = 0; i < std_.size(); ++i) {
        char b[160];
        std::snprintf(b, sizeof b, "  %-30s %+.2e      %+.2e\n", std_[i].sample->describe().c_str(), res.before_n[i], res.after_n[i]);
        std::cout << b;
    }
    if (simulated) {
        std::cout << "  validación (muestras fuera de la calibración)\n  muestra                        sin calibrar   calibrado\n";
        for (const auto& e : val.items()) {
            char b[160];
            std::snprintf(b, sizeof b, "  %-30s %+.2e      %+.2e\n", e.getString("muestra", "").c_str(), e.get("error_sin_calibrar", 0),
                          e.get("error_calibrado", 0));
            std::cout << b;
        }
    }
    if (a.has("salida")) std::cout << "  instrumento calibrado en " << a.str("salida") << "\n";
    return 0;
}

int cmdSweep(const Args& a, const Instrument& in, const Instrument& cal) {
    const double n0 = a.num("desde", 1.31), n1 = a.num("hasta", 1.53);
    const int steps = std::max(2, static_cast<int>(a.num("pasos", 23)));
    const Conditions c = conditions(a);
    Simulator sim(in);
    const Refractometer rf(cal);
    std::mt19937_64 rng(static_cast<unsigned long>(a.num("semilla", 1)));
    AcquireOptions ao;
    ao.noise = !a.has("sin-ruido");
    AnalysisOptions o = analysisOptions(a);
    std::ostringstream csv;
    csv << "n_verdadero,borde_px,error_gradiente,error_umbral,error_modelo\n";
    double rms[3] = {0, 0, 0};
    for (int i = 0; i < steps; ++i) {
        const double n = n0 + (n1 - n0) * i / (steps - 1);
        const AbbeSample s(n, 55.0, 0.0);
        const Profile P = sim.acquire(s, c, ao, rng), R = sim.acquire(AirSample{}, c, ao, rng), D = sim.dark(ao, rng);
        csv << fmt("%.6f", n);
        double edge = 0;
        std::string errs;
        for (int m = 0; m < 3; ++m) {
            o.method = static_cast<EdgeMethod>(m);
            const Reading r = rf.analyze(P, R, D, c, o);
            if (m == 0) edge = r.edge_px;
            const double e = r.ok ? r.n_T - n : std::nan("");
            rms[m] += e * e;
            errs += "," + fmt("%.3e", e);
        }
        csv << "," << fmt("%.2f", edge) << errs << "\n";
    }
    for (double& r : rms) r = std::sqrt(r / steps);
    if (a.has("salida")) writeText(a.str("salida"), csv.str());
    if (a.has("json")) {
        json::Value v = json::Value::object();
        v["rms_gradiente"] = rms[0];
        v["rms_umbral"] = rms[1];
        v["rms_modelo"] = rms[2];
        std::cout << json::dump(v) << "\n";
    } else {
        std::cout << csv.str() << "# RMS  gradiente " << fmt("%.2e", rms[0]) << "   umbral " << fmt("%.2e", rms[1]) << "   modelo "
                  << fmt("%.2e", rms[2]) << "\n";
    }
    return 0;
}

int cmdRepeat(const Args& a, const Instrument& in, const Instrument& cal) {
    const SamplePtr s = makeSample(a.str("muestra", "agua"));
    const int N = std::max(2, static_cast<int>(a.num("repeticiones", 30)));
    const Conditions c = conditions(a);
    Simulator sim(in);
    const Refractometer rf(cal);
    std::mt19937_64 rng(static_cast<unsigned long>(a.num("semilla", 1)));
    AcquireOptions ao;
    AnalysisOptions o = analysisOptions(a);
    std::vector<double> v[3];
    const Profile R = sim.acquire(AirSample{}, c, ao, rng), D = sim.dark(ao, rng);
    for (int k = 0; k < N; ++k) {
        const Profile P = sim.acquire(*s, c, ao, rng);
        for (int m = 0; m < 3; ++m) {
            o.method = static_cast<EdgeMethod>(m);
            v[m].push_back(rf.analyze(P, R, D, c, o).n_T);
        }
    }
    json::Value out = json::Value::object();
    out["muestra"] = s->describe();
    out["repeticiones"] = N;
    if (!a.has("json")) std::cout << "Repetibilidad (" << N << " medidas, " << s->describe() << ")\n";
    for (int m = 0; m < 3; ++m) {
        double mean = 0, var = 0;
        for (double x : v[m]) mean += x;
        mean /= N;
        for (double x : v[m]) var += (x - mean) * (x - mean);
        const double sd = std::sqrt(var / (N - 1));
        json::Value& e = out[edgeMethodName(static_cast<EdgeMethod>(m))];
        e["media"] = mean;
        e["desviacion"] = sd;
        if (!a.has("json"))
            std::cout << "  " << edgeMethodName(static_cast<EdgeMethod>(m)) << ":\tmedia " << fmt("%.6f", mean) << "   σ " << fmt("%.2e", sd) << "\n";
    }
    if (a.has("json")) std::cout << json::dump(out) << "\n";
    return 0;
}

int cmdTemperature(const Args& a, const Instrument& in, const Instrument& cal) {
    const SamplePtr s = makeSample(a.str("muestra", "agua"));
    const double t0 = a.num("desde", 10), t1 = a.num("hasta", 40);
    const int steps = std::max(2, static_cast<int>(a.num("pasos", 7)));
    Simulator sim(in);
    const Refractometer rf(cal);
    std::mt19937_64 rng(static_cast<unsigned long>(a.num("semilla", 1)));
    AcquireOptions ao;
    ao.noise = !a.has("sin-ruido");
    const AnalysisOptions o = analysisOptions(a);
    const double l0 = in.lambda0_um();
    const double n20 = s->index(l0, 20).real();
    json::Value rows = json::Value::array();
    if (!a.has("json")) std::cout << "T_C,n_verdadero_T,n_medido_T,nD20_ATC,error_ATC\n";
    for (int i = 0; i < steps; ++i) {
        const double T = t0 + (t1 - t0) * i / (steps - 1);
        const Conditions c{T, a.has("Tp") ? a.num("Tp", 20) : T};
        const Profile P = sim.acquire(*s, c, ao, rng), R = sim.acquire(AirSample{}, c, ao, rng), D = sim.dark(ao, rng);
        const Reading r = rf.analyze(P, R, D, c, o);
        const double nt = s->index(l0, T).real();
        if (a.has("json")) {
            json::Value e = r.toJson();
            e["n_verdadero_T"] = nt;
            e["error_ATC"] = r.n_20 - n20;
            rows.push(e);
        } else {
            std::cout << fmt("%.2f", T) << "," << fmt("%.6f", nt) << "," << fmt("%.6f", r.n_T) << "," << fmt("%.6f", r.n_20) << ","
                      << fmt("%.2e", r.n_20 - n20) << "\n";
        }
    }
    if (a.has("json")) std::cout << json::dump(rows) << "\n";
    return 0;
}

int cmdGeometry(const Args& a, const Instrument& in) {
    json::Value v = layoutJson(in, in.lambda0_um(), 20.0);
    v["vineteo"] = checkVignetting(in, in.lambda0_um(), 20.0).toJson();
    v["instrumento"] = in.toJson();
    const std::string text = json::dump(v) + "\n";
    if (a.has("salida")) {
        writeText(a.str("salida"), text);
        std::cout << "geometría guardada en " << a.str("salida") << "\n";
    } else {
        std::cout << text;
    }
    return 0;
}


// ---- modelos definidos en el CAD -------------------------------------------------------------
std::size_t utf8Width(const std::string& s) {
    std::size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

// Un diseño del CAD de tipo «instrumento» (M3) lleva la óptica del motor en «instrumento».
bool designIsInstrument(const Args& a) {
    const std::string k = a.has("diseno") ? "diseno" : (a.has("diseño") ? "diseño" : "");
    if (k.empty()) return false;
    return json::parseFile(a.str(k)).find("instrumento") != nullptr;
}

Instrument instrumentFromDesign(const Args& a) { return loadInstrument(a.str(a.has("diseno") ? "diseno" : "diseño")); }

Design loadDesign(const Args& a) {
    if (!a.has("diseno")) throw std::runtime_error("falta --diseno diseno.json (exportado del CAD)");
    return Design::load(a.str("diseno"));
}

// Óptica del instrumento de luz reflejada (M3): rayos LED → cara de entrada → cara de medida → cara de salida →
// lente → sensor, con la potencia que llega por cada uno (perfil del LED × reflectancia de Fresnel), y el perfil
// que ve el sensor. Mismo formato que la óptica de los modelos de láser (la interfaz los dibuja igual).
int cmdOpticsInstrument(const Args& a) {
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
    const Instrument in = instrumentFromDesign(a);
    const SamplePtr s = makeSample(a.str("muestra", "agua"));
    const double T = a.num("T", 20.0), Tp = a.num("Tp", T);
    const double l0 = in.lambda0_um();
    const Simulator sim(in);
    const Conditions c{T, Tp};
    const Layout L = computeLayout(in, l0, Tp);
    const double np = in.prismIndex(l0, Tp);
    const std::complex<double> ns = s->index(l0, T);
    const int N = in.sensor.pixels;
    const double pitch = in.sensor.pitch_mm();
    auto thetaAt = [&](double px) { return in.exitToInternal(in.pixelToExitAngle(px), np); };
    const double th0 = thetaAt(0), th1 = thetaAt(N - 1);
    const auto [nlo, nhi] = in.sensorRange(l0, Tp);
    const double nr = ns.real();
    const double edge_px = in.indexToPixel(nr, l0, Tp);
    const bool enSensor = std::isfinite(edge_px) && edge_px >= 0 && edge_px <= N - 1;

    json::Value v = json::Value::object();
    v["tipo"] = "instrumento";
    v["muestra"] = s->describe();
    v["T_C"] = T;
    v["Tp_C"] = Tp;
    v["longitud_onda_nm"] = in.source.center_nm;
    v["n_prisma"] = np;
    v["n_muestra"] = nr;
    v["theta_c_deg"] = nr < np ? std::asin(nr / np) / kDeg : kNaN;
    v["theta_min_deg"] = std::min(th0, th1) / kDeg;
    v["theta_max_deg"] = std::max(th0, th1) / kDeg;
    v["n_min"] = nlo;
    v["n_max"] = nhi;
    v["borde_px"] = enSensor ? edge_px : kNaN;
    v["borde_mm"] = enSensor ? edge_px * pitch : kNaN;
    v["dn_por_px"] = enSensor ? in.indexPerPixel(nr, l0, Tp) : kNaN;
    v["dn_por_mm"] = enSensor ? in.indexPerPixel(nr, l0, Tp) / pitch : kNaN;
    v["desenfoque_borde_mm"] = in.lens.blur_px * pitch;
    v["zona_iluminada_mm"] = json::Value::array(std::vector<double>{-in.source.spot_halfwidth_mm, in.source.spot_halfwidth_mm});

    // Perfil del sensor (irradiancia relativa) y cociente con el prisma seco.
    const auto irr = sim.irradiance(*s, c);
    const auto ratio = sim.idealRatio(*s, c);
    std::vector<double> smm(N);
    for (int i = 0; i < N; ++i) smm[i] = i * pitch;
    json::Value& pant = v["pantalla"];
    pant["s_mm"] = json::Value::array(smm);
    pant["intensidad"] = json::Value::array(irr);
    pant["cociente"] = json::Value::array(ratio);
    if (enSensor) {
        Ratio q;
        q.r = ratio;
        q.valid.assign(ratio.size(), 1);
        const Edge e = findEdgeGradient(q, 0);
        v["anchura_borde_mm"] = e.ok ? e.width_px * pitch : kNaN;
    } else {
        v["anchura_borde_mm"] = kNaN;
    }

    // Rayos: abanico de ángulos internos que cubre el sensor (con un margen a cada lado), todos desde el centro de la
    // cara de medida. Potencia = perfil angular del LED × reflectancia media (s, p) × transmisión de las dos caras.
    const int nray = std::max(3, static_cast<int>(a.num("dibujar", 41)));
    const double margen = 0.08 * std::fabs(th1 - th0);
    const double ta = std::min(th0, th1) - margen, tb = std::max(th0, th1) + margen;
    json::Value& rays = v["rayos"];
    rays = json::Value::array();
    double pTot = 0, pMuestra = 0;
    for (int i = 0; i < nray; ++i) {
        const double th = ta + (tb - ta) * i / (nray - 1);
        const TracedRay ill = traceIllumination(in, L, th, 0.0, l0, Tp);
        const TracedRay det = traceDetection(in, L, th, 0.0, l0, Tp);
        const double phi = th - in.beta();
        const auto Tr = fresnelTransmission(np, 1.0, phi);
        const Fresnel R = fresnel(np, ns, th);
        const double Rm = 0.5 * (Tr[0] * Tr[0] * R.Rs + Tr[1] * Tr[1] * R.Rp) / std::max(1e-12, 0.5 * (Tr[0] * Tr[0] + Tr[1] * Tr[1]));
        const double I = sim.illumination(th);
        pTot += I;
        pMuestra += I * (1 - Rm);
        json::Value r = json::Value::object();
        json::Value pts = json::Value::array();
        for (auto it = ill.points.rbegin(); it != ill.points.rend(); ++it) pts.push(json::Value::array(std::vector<double>{it->x, it->y}));
        for (std::size_t k = 1; k < det.points.size(); ++k) pts.push(json::Value::array(std::vector<double>{det.points[k].x, det.points[k].y}));
        r["puntos"] = pts;
        // «pantalla» = llega al sensor (la interfaz lo dibuja en rojo; lo demás, en naranja).
        r["estado"] = ill.ok && det.status == "sensor" ? "pantalla" : (ill.ok ? det.status : ill.status);
        r["potencia"] = I * Rm;
        r["theta_deg"] = th / kDeg;
        if (det.status == "sensor") r["pixel"] = det.pixel;
        rays.push(r);
    }
    v["fraccion_potencia_en_muestra"] = pTot > 0 ? pMuestra / pTot : 0.0;

    // Colocación de la fuente, la lente y el sensor (para dibujarlos).
    auto P = [](Vec2 p) { return json::Value::array(std::vector<double>{p.x, p.y}); };
    v["led"]["posicion"] = P(L.ledPosition);
    v["led"]["eje"] = P(L.ledAxis);
    v["lente"]["centro"] = P(L.lensCenter);
    v["lente"]["eje"] = P(L.lensAxis);
    v["lente"]["apertura_mm"] = in.lens.aperture_mm;
    v["lente"]["focal_mm"] = in.lens.focal_mm;
    const Vec2 s0 = L.sensorCenter - L.sensorDir * (0.5 * N * pitch);
    v["sensor_linea"]["origen"] = P(s0);
    v["sensor_linea"]["direccion"] = P(L.sensorDir);
    v["sensor_linea"]["longitud_mm"] = N * pitch;
    v["sensor_linea"]["pixeles"] = N;
    v["sensor_linea"]["paso_um"] = in.sensor.pitch_um;

    if (a.has("json")) {
        std::cout << json::dump(v, 0) << "\n";
        return 0;
    }
    std::cout << "Óptica del instrumento: " << s->describe() << " a " << fmt("%.1f", T) << " °C (prisma a " << fmt("%.1f", Tp) << " °C)\n"
              << "  n prisma " << fmt("%.6f", np) << "   n muestra " << fmt("%.6f", nr) << "\n"
              << "  sensor: n = " << fmt("%.4f", nlo) << " … " << fmt("%.4f", nhi) << "   (θ = " << fmt("%.2f", std::min(th0, th1) / kDeg) << " … "
              << fmt("%.2f", std::max(th0, th1) / kDeg) << "°)\n";
    if (enSensor)
        std::cout << "  borde en el píxel " << fmt("%.1f", edge_px) << " (" << fmt("%.2f", edge_px * pitch) << " mm), "
                  << fmt("%.2e", in.indexPerPixel(nr, l0, Tp)) << " de índice por píxel\n";
    else
        std::cout << "  el borde cae fuera del sensor\n";
    return 0;
}

int cmdOptics(const Args& a) {
    if (designIsInstrument(a)) return cmdOpticsInstrument(a);
    const LaserRefractometer lr(loadDesign(a));
    const SamplePtr s = makeSample(a.str("muestra", "agua"));
    const double T = a.num("T", 20.0), Tp = a.num("Tp", T);
    const LaserResult r = lr.simulate(*s, T, Tp, static_cast<int>(a.num("rayos", 4001)), static_cast<int>(a.num("dibujar", 41)));
    if (a.has("json")) {
        json::Value v = r.toJson();
        v["muestra"] = s->describe();
        v["T_C"] = T;
        v["Tp_C"] = Tp;
        std::cout << json::dump(v, 0) << "\n";
        return 0;
    }
    std::cout << "Óptica del diseño " << lr.design().model << " (" << lr.design().source << "): " << s->describe() << "\n"
              << "  λ = " << fmt("%.1f", r.lambda_nm) << " nm   n_prisma = " << fmt("%.6f", r.n_prism) << "   n_muestra = " << fmt("%.6f", r.n_sample) << "\n"
              << "  ángulo crítico      " << fmt("%.3f", r.theta_c_deg) << " °   (el abanico cubre " << fmt("%.2f", r.theta_min_deg) << "–"
              << fmt("%.2f", r.theta_max_deg) << " °)\n"
              << "  rango medible       n = " << fmt("%.4f", r.n_min) << " – " << fmt("%.4f", r.n_max) << "\n"
              << "  borde en la regla   " << (std::isfinite(r.edge_s) ? fmt("%.2f", r.edge_s) + " mm" : std::string("fuera de la pantalla")) << "\n"
              << "  nitidez del borde   σ = " << fmt("%.2f", r.edge_blur_mm) << " mm   (transición 10–90 %: " << fmt("%.1f", r.edge_width_mm) << " mm)\n"
              << "  sensibilidad        " << fmt("%.2e", r.dn_ds) << " por mm\n"
              << "  potencia en muestra " << fmt("%.1f", 100 * r.power_into_sample) << " % del láser\n"
              << "  zona iluminada      x = " << fmt("%.2f", r.hit_x_min) << " … " << fmt("%.2f", r.hit_x_max) << " mm\n";
    return 0;
}

int cmdRuler(const Args& a) {
    const LaserRefractometer lr(loadDesign(a));
    if (!a.has("posicion")) throw std::runtime_error("regla: falta --posicion (mm leídos en la regla)");
    RulerCalibration cal;
    if (a.has("agua")) {
        cal.has_water = true;
        cal.water = {a.num("agua", 0), a.num("T-agua", a.num("T", 20))};
    }
    if (a.has("patron")) {
        if (!cal.has_water) throw std::runtime_error("regla: el segundo patrón requiere también el cero con agua (--agua)");
        cal.has_second = true;
        cal.second_spec = a.str("patron");
        cal.second = {a.num("posicion-patron", 0), a.num("T-patron", a.num("T", 20))};
    }
    const RulerResult r = interpretRuler(lr, {a.num("posicion", 0), a.num("T", 20)}, cal);
    if (a.has("json")) {
        std::cout << json::dump(r.toJson()) << "\n";
        return 0;
    }
    std::cout << "Lectura " << fmt("%.2f", a.num("posicion", 0)) << " mm a " << fmt("%.1f", a.num("T", 20)) << " °C"
              << (cal.has_water ? (cal.has_second ? " (calibrado con agua y " + cal.second_spec + ")" : std::string(" (cero con agua)")) : std::string(" (sin calibrar)"))
              << "\n  n(λ láser, T)  " << fmt("%.5f", r.n_lambda_T) << "\n  nD(T)          " << fmt("%.5f", r.nD_T) << "\n  nD20 (ATC)     "
              << fmt("%.5f", r.nD20) << "\n  Brix           " << (std::isfinite(r.brix) ? fmt("%.2f", r.brix) + " °Bx" : std::string("fuera de tabla")) << "\n";
    return 0;
}

// Opciones de presión del presupuesto: sensor ambiental (barómetro) y celda cerrada (M3 ultra).
PressureOptions pressureOptions(const Args& a) {
    PressureOptions p;
    p.barometer = a.has("barometro") || a.has("barómetro");
    p.air_change_hPa = a.num("variacion-presion", p.air_change_hPa);
    p.air_change_C = a.num("variacion-T-aire", p.air_change_C);
    p.barometer_hPa = a.num("barometro-hPa", p.barometer_hPa);
    p.barometer_C = a.num("barometro-C", p.barometer_C);
    p.sealed = a.has("celda-cerrada");
    p.sample_gauge_hPa = a.num("sobrepresion", p.sample_gauge_hPa);
    p.sample_sensor = a.has("sensor-presion");
    p.sample_sensor_hPa = a.num("sensor-presion", p.sample_sensor_hPa);
    return p;
}

int cmdUncertainty(const Args& a) {
    const SamplePtr s = makeSample(a.str("muestra", "agua"));
    UncertaintyBudget b;
    const bool instrumento = designIsInstrument(a);
    if ((a.has("diseno") || a.has("diseño")) && !instrumento) {
        const LaserRefractometer lr(loadDesign(a));
        b = uncertaintyBudget(lr, *s, a.num("T", 22.0), a.num("gradiente", 0.5));
        if (!a.has("sin-presion")) {
            addPressureItems(b, *s, s->index(kSodiumD_um, a.num("T", 22.0)).real(), pressureOptions(a));
            recomputeBudgetTotals(b);
        }
    } else {
        // Instrumento de referencia (M3): el de su diseño del CAD, --config o el diseño por defecto.
        const Instrument in = instrumento ? instrumentFromDesign(a) : (a.has("config") ? loadInstrument(a.str("config")) : defaultInstrument());
        InstrumentBudgetOptions o;
        o.T_C = a.num("T", 20.0);
        o.gradient_C = a.num("gradiente", o.gradient_C);
        o.thermometer_C = a.num("termometro", o.thermometer_C);
        o.prism_offset_C = a.num("desfase-prisma", o.prism_offset_C);
        o.wavelength_tol_nm = a.num("tolerancia-nm", o.wavelength_tol_nm);
        if (a.has("patrones")) o.standards = splitList(a.str("patrones"));
        if (a.has("metodo")) o.analysis.method = parseEdgeMethod(a.str("metodo"));
        o.calibrations = static_cast<int>(a.num("calibraciones", o.calibrations));
        o.pressure_items = !a.has("sin-presion");
        o.frames = static_cast<int>(a.num("lecturas", o.frames));
        o.standards_u = a.num("u-patrones", o.standards_u);
        o.pressure = pressureOptions(a);
        o.seed = static_cast<unsigned>(a.num("semilla", o.seed));
        b = instrumentUncertaintyBudget(in, *s, o);
    }
    if (a.has("json")) {
        std::cout << json::dump(b.toJson()) << "\n";
        return 0;
    }
    const bool laser = (a.has("diseno") || a.has("diseño")) && !instrumento;
    std::cout << "Presupuesto de incertidumbre" << (laser ? "" : " (instrumento de referencia)") << ": " << s->describe() << " a "
              << a.num("T", laser ? 22.0 : 20.0) << " °C\n";
    std::size_t w = 0;
    for (const auto& i : b.items) w = std::max(w, utf8Width(i.name));
    for (const auto& i : b.items)
        std::cout << "  " << i.name << std::string(w + 2 - utf8Width(i.name), ' ') << fmt("%.1e", i.u_n) << "   " << i.note << "\n";
    std::cout << "  incertidumbre típica combinada  u(n) = " << fmt("%.1e", b.u_n) << "   U(k=2) = " << fmt("%.1e", b.U_n) << "\n"
              << "  en °Brix                        u = " << fmt("%.2f", b.u_brix) << "   U(k=2) = " << fmt("%.2f", b.U_brix) << " °Bx\n";
    return 0;
}

int cmdDetectorInstrument(const Args& a) {
    const Instrument in = instrumentFromDesign(a);
    const SamplePtr s = makeSample(a.str("muestra", "agua"));
    const double T = a.num("T", 20.0), Tp = a.num("Tp", T);
    AnalysisOptions o = analysisOptions(a);
    if (!a.has("metodo")) o.method = EdgeMethod::Model;
    const DetectorResult r = simulateInstrumentDetector(in, *s, T, Tp, static_cast<int>(a.num("ensayos", 100)),
                                                        static_cast<int>(a.num("lecturas", 16)), o,
                                                        static_cast<unsigned>(a.num("semilla", 12345)));
    if (a.has("json")) {
        std::cout << json::dump(r.toJson(a.has("perfiles"))) << "\n";
        return 0;
    }
    std::cout << "Sensor " << in.sensor.model << " del instrumento (" << in.sensor.pixels << " px de " << fmt("%.1f", in.sensor.pitch_um)
              << " µm, LED " << fmt("%.1f", in.source.center_nm) << " nm, " << r.frames << " lecturas, método " << r.method
              << "): " << s->describe() << " a " << fmt("%.1f", T) << " °C\n";
    if (!r.ok) {
        std::cout << "  " << r.message << "\n";
        return 2;
    }
    std::cout << "  borde (ángulo crítico)  " << fmt("%.2f", r.edge_true_px) << " px\n"
              << "  borde sin ruido         " << fmt("%.2f", r.edge_ideal_px) << " px   (sesgo del método " << fmt("%+.2f", r.edge_ideal_px - r.edge_true_px)
              << " px)\n"
              << "  con ruido               " << fmt("%.3f", r.edge_mean_px) << " ± " << fmt("%.3f", r.edge_std_px) << " px   (" << r.trials
              << " ensayos, " << r.failures << " fallos)\n"
              << "  índice                  " << fmt("%.6f", r.n_mean) << " ± " << fmt("%.1e", r.n_std) << "   (verdadero " << fmt("%.6f", r.n_true)
              << ", error " << fmt("%+.1e", r.n_mean - r.n_true) << ")\n"
              << "  anchura del borde       " << fmt("%.0f", r.width_px) << " px (10–90 %)\n"
              << "  sensibilidad            " << fmt("%.2e", r.dn_dpx) << " por píxel\n"
              << "  señal en la meseta      " << fmt("%.0f", r.signal_e) << " e⁻   SNR por lectura " << fmt("%.0f", r.snr) << "\n";
    if (std::isfinite(r.brix_mean))
        std::cout << "  °Brix                   " << fmt("%.3f", r.brix_mean) << " ± " << fmt("%.3f", r.brix_std) << "\n";
    return 0;
}

int cmdDetector(const Args& a) {
    if (designIsInstrument(a)) return cmdDetectorInstrument(a);
    Design dz = loadDesign(a);
    if (a.has("moteado-fijo")) dz.detector.speckle_varies = false;  // sin motor de vibración
    if (a.has("lecturas")) dz.detector.frames = static_cast<int>(a.num("lecturas", dz.detector.frames));
    const LaserRefractometer lr(dz);
    const SamplePtr s = makeSample(a.str("muestra", "agua"));
    const double T = a.num("T", 20.0);
    const DetectorResult r = simulateDetector(lr, *s, T, a.num("Tp", T), static_cast<int>(a.num("ensayos", 200)),
                                              static_cast<unsigned>(a.num("semilla", 12345)));
    if (a.has("json")) {
        std::cout << json::dump(r.toJson(a.has("perfiles"))) << "\n";
        return 0;
    }
    const auto& q = lr.design().detector;
    std::cout << "Detector " << q.model << " (" << q.pixels << " px de " << fmt("%.1f", q.pitch_um) << " µm, " << q.frames
              << " lecturas): " << s->describe() << " a " << fmt("%.1f", T) << " °C\n";
    if (!r.ok) {
        std::cout << "  " << r.message << "\n";
        return 2;
    }
    std::cout << "  borde (ángulo crítico)  " << fmt("%.2f", r.edge_true_px) << " px\n"
              << "  borde sin ruido         " << fmt("%.2f", r.edge_ideal_px) << " px   (sesgo del método " << fmt("%+.2f", r.edge_ideal_px - r.edge_true_px)
              << " px)\n"
              << "  con ruido               " << fmt("%.2f", r.edge_mean_px) << " ± " << fmt("%.3f", r.edge_std_px) << " px   (" << r.trials
              << " ensayos, " << r.failures << " fallos)\n"
              << "  anchura del borde       " << fmt("%.0f", r.width_px) << " px (10–90 %)\n"
              << "  sensibilidad            " << fmt("%.2e", r.dn_dpx) << " por píxel   → σ(n) = " << fmt("%.1e", std::fabs(r.dn_dpx) * r.edge_std_px)
              << "\n"
              << "  señal en la meseta      " << fmt("%.0f", r.signal_e) << " e⁻   SNR por lectura " << fmt("%.0f", r.snr) << "\n";
    return 0;
}

int cmdThermal(const Args& a) {
    Design d = loadDesign(a);
    if (a.has("consigna")) d.control.setpoint_C = a.num("consigna", 20);
    ThermalScenario sc = a.has("escenario") ? ThermalScenario::fromJson(json::parseFile(a.str("escenario"))) : ThermalScenario{};
    // «electronica_desde»: el calor de cada placa se lee de electronica.json (campo calor_W de cada componente),
    // con la ruta relativa al escenario. Así hay un solo sitio donde se dice cuánto disipa cada placa.
    if (a.has("escenario")) {
        const json::Value ev = json::parseFile(a.str("escenario"));
        const std::string rel = ev.getString("electronica_desde", "");
        if (!rel.empty() && sc.electronics.empty()) {
            const auto base = std::filesystem::path(a.str("escenario")).parent_path();
            const json::Value el = json::parseFile((base / rel).string());
            for (const auto& c : el.find("componentes")->items())
                if (const auto* w = c.find("calor_W")) {
                    if (c.getBool("calor_en_disipador", false)) sc.other_consumption_W += w->asNumber();
                    else sc.electronics.emplace_back(c.getString("id", "?"), w->asNumber());
                }
        }
    }
    if (a.has("aire-K-W")) sc.air_rise_K_W = a.num("aire-K-W", sc.air_rise_K_W);
    if (a.has("sin-electronica")) sc.electronics.clear();
    if (!a.has("escenario")) {
        sc.T_sample0 = 8.0;  // por defecto: muestra recién sacada de la nevera
        sc.sample = "sacarosa:12";
    }
    if (a.has("muestra")) sc.sample = a.str("muestra");
    sc.T_ambient = a.num("T-amb", sc.T_ambient);
    if (a.has("T-muestra")) sc.T_sample0 = a.num("T-muestra", 20);
    sc.relative_humidity = a.num("HR", sc.relative_humidity);
    sc.duration_s = a.num("duracion", sc.duration_s);
    sc.dt_s = a.num("paso", sc.dt_s);
    sc.dx_mm = a.num("malla", sc.dx_mm);
    sc.snapshots = static_cast<int>(a.num("instantaneas", sc.snapshots));
    sc.h_conv = a.num("h", sc.h_conv);
    sc.laser_absorptance = a.num("absorcion", sc.laser_absorptance);
    if (a.has("tapa")) sc.lid = true;
    if (a.has("placa")) sc.material_override["base"] = a.str("placa");
    if (a.has("pasta")) {
        sc.contact_resistance["base|prisma"] = 1e-5;
        sc.contact_resistance["base|termometro"] = 1e-5;
    }
    if (a.has("termometro-en")) sc.thermometer_location = a.str("termometro-en");
    if (a.has("sin-control")) sc.control = false;
    if (a.has("sin-mejillas")) sc.clamps.clear();
    if (a.has("sin-anclajes")) sc.anchors = false;
    const ThermalResult r = simulateThermal(d, sc);
    const json::Value v = r.toJson(!a.has("sin-instantaneas"));
    if (a.has("salida")) writeText(a.str("salida"), json::dump(v, 0) + "\n");
    if (a.has("json") && !a.has("salida")) {
        std::cout << json::dump(v, 0) << "\n";
        return 0;
    }
    const std::size_t L = r.t.size() - 1;
    std::cout << "Térmico " << d.model << ": " << sc.sample << " a " << fmt("%.1f", std::isfinite(sc.T_sample0) ? sc.T_sample0 : sc.T_ambient)
              << " °C en ambiente de " << fmt("%.1f", sc.T_ambient) << " °C, " << fmt("%.0f", sc.duration_s) << " s (malla " << r.nx << "×" << r.nz << ")\n";
    std::cout << "  pieza          material        masa (g)  C (J/K)   T final (°C)  energía (J)\n";
    for (std::size_t p = 0; p < r.parts.size(); ++p) {
        char line[200];
        std::snprintf(line, sizeof line, "  %-14s %-15s %8.2f  %7.3f   %8.3f      %+8.2f\n", r.parts[p].role.c_str(), r.parts[p].material.c_str(),
                      r.parts[p].mass_g, r.parts[p].heat_capacity_J_K, r.part_mean_T[p][L], r.part_stored_J[p][L]);
        std::cout << line;
    }
    for (const auto& an : r.anchors) {
        std::string toca;
        for (const auto& t : an.touches) toca += (toca.empty() ? "" : ", ") + t;
        char line[260];
        std::snprintf(line, sizeof line, "  anclaje %-14s %-11s %8.2f  %7.3f   %8.3f      toca %s (G %.4f W/K; aire %.4f W/K): recibe %+.3f W\n",
                      an.name.c_str(), an.material.c_str(), an.mass_g, an.heat_capacity_J_K, an.T_last, toca.c_str(), an.G_contact_W_K,
                      an.G_air_W_K, an.W_last);
        std::cout << line;
    }
    std::cout << "  flujos al final:";
    for (const auto& f : r.flows) std::cout << "  " << r.parts[f.a].role << "→" << r.parts[f.b].role << " " << fmt("%+.3f", f.W[L]) << " W";
    std::cout << "\n  T contacto " << fmt("%.2f", r.T_contact[L]) << " °C   termómetro " << fmt("%.1f", r.T_reading[L]) << " °C\n"
              << "  °Brix real " << fmt("%.2f", r.brix_true) << "   estimado al final " << fmt("%.2f", r.brix_est[L]) << "   error < 0,1 °Bx desde t = "
              << (r.t_brix_ok >= 0 ? fmt("%.0f", r.t_brix_ok) + " s" : std::string("nunca")) << "\n"
              << "  balance de energía: " << fmt("%.2e", r.balance_J[L]) << " J\n";
    if (!r.control_W.empty())
        std::cout << "  control (" << d.control.actuator << ", consigna " << fmt("%.1f", d.control.setpoint_C) << " °C): pico "
                  << fmt("%.2f", r.control_peak_W) << " W (eléctrica " << fmt("%.1f", r.control_elec_peak_W) << " W), media final " << fmt("%+.2f", r.control_mean_last_W) << " W, oscilación final de T contacto "
                  << fmt("%.3f", r.T_contact_spread_last) << " °C\n";
    if (r.control_I_peak_A > 0)
        std::cout << "  Peltier: corriente máx " << fmt("%.2f", r.control_I_peak_A) << " A, eficiencia final (calor/eléctrica) " << fmt("%.2f", r.control_cop_last)
                  << ", saturada el " << fmt("%.0f", 100 * r.control_saturated_frac) << " % del final; disipador a " << fmt("%.1f", r.sink_T_last_C) << " °C\n";
    {
        const double tot = r.electronics_W + sc.other_consumption_W + r.driver_loss_mean_last_W + r.control_elec_mean_last_W;
        std::cout << "  electrónica " << fmt("%.2f", r.electronics_W + sc.other_consumption_W) << " W + pérdidas del driver " << fmt("%.2f", r.driver_loss_mean_last_W) << " W + Peltier "
                  << fmt("%.2f", r.control_elec_mean_last_W) << " W = " << fmt("%.2f", tot) << " W (" << fmt("%.2f", tot / sc.supply_V) << " A a " << fmt("%.0f", sc.supply_V)
                  << " V); aire junto a la óptica " << fmt("%+.1f", r.T_air_last_C - sc.T_ambient) << " °C sobre el ambiente\n";
    }
    if (a.has("salida")) std::cout << "  resultado completo en " << a.str("salida") << "\n";
    return 0;
}

int cmdSamples() {
    // Catálogo de muestras: especificación, magnitud, rango y nD20 en los extremos.
    json::Value v = json::Value::array();
    auto row = [&](const std::string& spec, const std::string& name, const std::string& quantity, double c0, double c1, const std::string& src, double n20) {
        json::Value e = json::Value::object();
        e["muestra"] = spec;
        e["nombre"] = name;
        e["magnitud"] = quantity;
        e["rango"] = json::Value::array(std::vector<double>{c0, c1});
        e["fuente"] = src;
        e["nD20"] = n20;
        v.push(e);
    };
    row("agua", "agua pura", "", 0, 0, "IAPWS R9-97", makeSample("agua")->nD(20.0));
    row("sacarosa:20", "disolución de sacarosa", "sacarosa (°Bx)", 0, 85, "ICUMSA", makeSample("sacarosa:20")->nD(20.0));
    for (const auto& c : sampleCatalog()) {
        const auto s = makeSample(c.quantity.empty() ? c.key : c.key + ":" + std::to_string(static_cast<int>(c.c_default)));
        row(s->spec(), c.name, c.quantity.empty() ? "" : c.quantity + " (" + c.unit + ")", c.c_min, c.c_max, c.source, s->nD(20.0));
    }
    std::cout << json::dump(v) << "\n";
    return 0;
}

// Celda de cilindros concéntricos (M3 ultra): térmico axisimétrico, láser + Peltier, presión y piezos.
int cmdCell(const Args& a) {
    if (!a.has("celda")) throw std::runtime_error("falta --celda celda.json");
    const json::Value cj = json::parseFile(a.str("celda"));
    const CellConfig cfg = CellConfig::fromJson(cj);
    CellScenario sc;
    if (const auto* e = cj.find("escenario")) sc = CellScenario::fromJson(*e);
    if (a.has("escenario")) sc = CellScenario::fromJson(json::parseFile(a.str("escenario")));
    sc.sample = a.str("muestra", sc.sample);
    sc.T_ambient = a.num("T-amb", sc.T_ambient);
    sc.T_sample0 = a.num("T-muestra", sc.T_sample0);
    sc.duration_s = a.num("duracion", sc.duration_s);
    sc.dt_s = a.num("paso", sc.dt_s);
    if (a.has("sin-eventos")) sc.events.clear();
    const CellResult r = simulateCell(cfg, sc);
    if (a.has("json") || a.has("salida")) {
        const std::string text = json::dump(r.toJson(!a.has("sin-instantaneas")), a.has("salida") ? 0 : 2) + "\n";
        if (a.has("salida")) {
            writeText(a.str("salida"), text);
            std::cout << "resultado guardado en " << a.str("salida") << "\n";
        } else {
            std::cout << text;
        }
        if (!a.has("salida")) return 0;
    }
    std::cout << "Celda " << cfg.name << ": " << sc.sample << ", ambiente " << fmt("%.1f", sc.T_ambient) << " °C, muestra a "
              << fmt("%.1f", sc.T_sample0) << " °C (entra a " << fmt("%.2f", r.T_sample_in_C) << " °C), " << fmt("%.0f", sc.duration_s) << " s\n"
              << "  muestra " << fmt("%.0f", r.sample_volume_uL) << " µL; gas del hueco G = " << fmt("%.4f", r.G_gas_W_K) << " W/K\n"
              << "  último 20 %:\n"
              << "    contacto − termistor interior   " << fmt("%+.4f", r.gradient_mean_C) << " °C\n"
              << "    estabilidad del contacto        " << fmt("%.2f", r.contact_std_mK) << " mK (σ)\n"
              << "    prisma − termistor              " << fmt("%+.4f", r.prism_offset_C) << " °C\n"
              << "    láser                           " << fmt("%.3f", r.laser_mean_W) << " W (saturado " << fmt("%.0f", 100 * r.laser_saturated_frac) << " %)\n"
              << "    Peltier                         " << fmt("%.2f", r.peltier_elec_mean_W) << " W eléctricos (saturada " << fmt("%.0f", 100 * r.peltier_saturated_frac) << " %)\n"
              << "    disipador pasivo                " << fmt("%.1f", r.sink_T_C) << " °C\n"
              << "    consumo total                   " << fmt("%.2f", r.total_W) << " W\n"
              << "    presión de la muestra           " << fmt("%.1f", r.P_mean_hPa) << " ± " << fmt("%.2f", r.P_std_hPa) << " hPa\n"
              << "  dn/dT = " << fmt("%.2e", r.dn_dT) << " /K, dn/dP = " << fmt("%.2e", r.dn_dP_per_bar) << " /bar\n"
              << "  medida lista (|error| < " << sc.target_brix << " °Bx) a los " << (r.t_ready_s >= 0 ? fmt("%.0f", r.t_ready_s) + " s" : std::string("— (no se alcanza)"))
              << "; error final " << fmt("%+.4f", r.error_final_brix) << " °Bx\n";
    for (const auto& [t, w] : r.piezo_detections) std::cout << "  piezo: transitorio a " << fmt("%.2f", t) << " s → " << w << "\n";
    return 0;
}

int cmdMaterials() {
    json::Value v = json::Value::array();
    for (const auto& m : thermalCatalog()) {
        json::Value e = json::Value::object();
        e["nombre"] = m.name;
        e["k_W_mK"] = m.k;
        e["rho_kg_m3"] = m.rho;
        e["c_J_kgK"] = m.c;
        e["emisividad"] = m.emissivity;
        v.push(e);
    }
    std::cout << json::dump(v) << "\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const Args a = parseArgs(argc, argv);
        if (a.command.empty() || a.command == "ayuda" || a.command == "--help" || a.command == "-h") {
            std::cout << kUsage;
            return a.command.empty() ? 1 : 0;
        }
        if (a.command == "diseno" || a.command == "diseño") return cmdDesign(a);
        if (a.command == "optica" || a.command == "óptica") return cmdOptics(a);
        if (a.command == "regla") return cmdRuler(a);
        if (a.command == "incertidumbre") return cmdUncertainty(a);
        if (a.command == "detector") return cmdDetector(a);
        if (a.command == "termico" || a.command == "térmico") return cmdThermal(a);
        if (a.command == "materiales") return cmdMaterials();
        if (a.command == "celda") return cmdCell(a);
        if (a.command == "muestras") return cmdSamples();
        // --config, o el diseño del CAD si es un instrumento (M3), o el instrumento de referencia.
        const Instrument in = a.has("config") ? loadInstrument(a.str("config"))
                                              : (designIsInstrument(a) ? instrumentFromDesign(a) : defaultInstrument());
        const Instrument cal = a.has("calibrado") ? loadInstrument(a.str("calibrado")) : in;
        if (a.command == "config") {
            std::cout << json::dump(in.toJson()) << "\n";
            return 0;
        }
        if (a.command == "indice" || a.command == "índice") return cmdIndex(a, in);
        if (a.command == "simular") return cmdSimulate(a, in);
        if (a.command == "medir") return cmdMeasure(a, in, cal);
        if (a.command == "analizar") return cmdAnalyze(a, cal);
        if (a.command == "calibrar") return cmdCalibrate(a, cal);
        if (a.command == "barrido") return cmdSweep(a, in, cal);
        if (a.command == "repetibilidad") return cmdRepeat(a, in, cal);
        if (a.command == "temperatura") return cmdTemperature(a, in, cal);
        if (a.command == "geometria" || a.command == "geometría") return cmdGeometry(a, in);
        std::cerr << "orden desconocida «" << a.command << "»\n\n" << kUsage;
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
}
