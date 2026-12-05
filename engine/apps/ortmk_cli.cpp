// O_RTMk — línea de órdenes del motor del refractómetro. Ver docs/guia_tecnica.pdf.
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "ortmk/Analysis.hpp"
#include "ortmk/Instrument.hpp"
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
              << "  Brix (ICUMSA)    " << (std::isfinite(r.brix) ? fmt("%.3f", r.brix) + " °Bx" : std::string("fuera de tabla")) << "\n"
              << "  resolución       " << fmt("%.2e", r.dn_dpx) << " por píxel\n";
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
        std::cout << json::dump(v) << "\n";
    } else {
        std::cout << "Medida simulada: " << s->describe() << "\n";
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

}  // namespace

int main(int argc, char** argv) {
    try {
        const Args a = parseArgs(argc, argv);
        if (a.command.empty() || a.command == "ayuda" || a.command == "--help" || a.command == "-h") {
            std::cout << kUsage;
            return a.command.empty() ? 1 : 0;
        }
        if (a.command == "diseno" || a.command == "diseño") return cmdDesign(a);
        const Instrument in = a.has("config") ? loadInstrument(a.str("config")) : defaultInstrument();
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
