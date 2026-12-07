// O_RTMk: pruebas del motor (sin dependencias; ejecutar `ortmk_tests` o `ctest`).
#include <cmath>
#include <functional>
#include <iostream>
#include <random>
#include <sstream>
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
#include "ortmk/Numerics.hpp"
#include "ortmk/Optics.hpp"
#include "ortmk/Raytrace.hpp"
#include "ortmk/Sample.hpp"
#include "ortmk/Simulator.hpp"

using namespace ortmk;

// ---- mini framework ------------------------------------------------------------------
namespace {
struct TestCase {
    std::string name;
    std::function<void()> fn;
};
std::vector<TestCase>& registry() {
    static std::vector<TestCase> r;
    return r;
}
struct Registrar {
    Registrar(const char* n, std::function<void()> f) { registry().push_back({n, std::move(f)}); }
};
struct Failure {
    std::string msg;
};

#define TEST(name)                                 \
    static void name();                            \
    static Registrar reg_##name(#name, name);      \
    static void name()
#define CHECK(cond)                                                                                         \
    do {                                                                                                    \
        if (!(cond)) throw Failure{std::string(__FILE__) + ":" + std::to_string(__LINE__) + "  " #cond};    \
    } while (0)
#define CHECK_ABS(a, b, tol)                                                                             \
    do {                                                                                                 \
        const double _a = (a), _b = (b);                                                                 \
        if (!(std::fabs(_a - _b) <= (tol))) {                                                            \
            std::ostringstream _s;                                                                       \
            _s.precision(10);                                                                            \
            _s << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a << " ≠ " << _b << " (tol " << (tol) << ")"; \
            throw Failure{_s.str()};                                                                     \
        }                                                                                                \
    } while (0)
#define CHECK_THROWS(expr)            \
    do {                              \
        bool _t = false;              \
        try {                         \
            (void)(expr);             \
        } catch (...) {               \
            _t = true;                \
        }                             \
        CHECK(_t);                    \
    } while (0)

struct Acq {
    Profile P, R, D;
};
Acq acquire(const Simulator& sim, const Sample& s, const Conditions& c, bool noise, std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    AcquireOptions o;
    o.noise = noise;
    return {sim.acquire(s, c, o, rng), sim.acquire(AirSample{}, c, o, rng), sim.dark(o, rng)};
}
}  // namespace

// ---- JSON ----------------------------------------------------------------------------------
TEST(json_ida_y_vuelta) {
    const auto v = json::parse(R"({"a": 1.5, "b": [1, 2, {"c": "ñá\n"}], "d": true, "e": null})");
    CHECK_ABS(v.get("a", 0), 1.5, 0);
    CHECK(v.at("b").items().size() == 3);
    CHECK(v.at("b").items()[2].getString("c", "") == "ñá\n");
    CHECK(v.getBool("d", false));
    CHECK(v.at("e").isNull());
    const auto w = json::parse(json::dump(v));
    CHECK(json::dump(w) == json::dump(v));
    CHECK_THROWS(json::parse("{\"a\": }"));
    CHECK_THROWS(json::parse("[1, 2"));
}

// ---- materiales ----------------------------------------------------------------------------
TEST(vidrios_coinciden_con_catalogo) {
    for (const auto& g : glassCatalog()) {
        CHECK_ABS(g.nd(), g.nd_catalog, 2e-5);
        CHECK_ABS(g.abbe(), g.vd_catalog, 0.02);
    }
    CHECK_THROWS(glassByName("vidrio-inexistente"));
}

TEST(aire_ciddor) {
    // n − 1 del aire estándar a 589,3 nm ≈ 2,77·10⁻⁴.
    CHECK_ABS(airIndex(0.5893) - 1.0, 2.7715e-4, 2e-7);
    CHECK(airIndex(0.45) > airIndex(0.70));
}

TEST(agua_iapws_y_densidad) {
    CHECK_ABS(waterDensity(4.0), 999.9750, 1e-3);
    CHECK_ABS(waterDensity(20.0), 998.2067, 1e-3);
    // nD del agua relativo al aire (tablas de refractometría).
    CHECK_ABS(waterIndex(kSodiumD_um, 15.0), 1.33339, 3e-5);
    CHECK_ABS(waterIndex(kSodiumD_um, 20.0), 1.33299, 3e-5);
    CHECK_ABS(waterIndex(kSodiumD_um, 25.0), 1.33250, 3e-5);
    CHECK_ABS(waterIndex(kSodiumD_um, 30.0), 1.33194, 3e-5);
    // Dispersión normal.
    CHECK(waterIndex(0.4861, 20) > waterIndex(0.6563, 20));
}

TEST(sacarosa_icumsa) {
    for (const auto& [b, n] : sucroseTable()) {
        CHECK_ABS(sucroseIndex20(b), n, 1e-12);
        CHECK_ABS(brixFromIndex20(n), b, 1e-6);
    }
    // Monótona y suave: segundas diferencias pequeñas y positivas.
    const auto& t = sucroseTable();
    for (std::size_t k = 1; k + 1 < t.size(); ++k) {
        const double d2 = t[k + 1][1] - 2 * t[k][1] + t[k - 1][1];
        CHECK(d2 > 0 && d2 < 6e-4);
    }
    for (double b = 0; b <= 85; b += 0.7) CHECK_ABS(brixFromIndex20(sucroseIndex20(b)), b, 1e-6);
    CHECK(std::isnan(brixFromIndex20(1.30)));
    CHECK(std::isnan(brixFromIndex20(1.55)));
}

TEST(muestras) {
    CHECK_ABS(makeSample("agua")->nD(), waterIndex(kSodiumD_um, 20), 0);
    CHECK_ABS(makeSample("sacarosa:40")->nD(), 1.39986, 1e-5);
    const auto s = makeSample("n:1.47:40:-3e-4");
    CHECK_ABS(s->nD(20), 1.47, 1e-12);
    CHECK_ABS(s->nD(30), 1.47 - 3e-3, 1e-12);
    // Número de Abbe reproducido por el modelo de Cauchy.
    const double nF = s->index(0.4861327, 20).real(), nC = s->index(0.6562725, 20).real();
    CHECK_ABS((1.47 - 1) / (nF - nC), 40.0, 1e-9);
    CHECK_ABS(makeSample(s->spec())->nD(), 1.47, 1e-12);
    CHECK_THROWS(makeSample("mercurio"));
    CHECK_THROWS(makeSample("sacarosa:90"));
}

// ---- Fresnel -------------------------------------------------------------------------------
TEST(fresnel_casos_limite) {
    const double n1 = 1.78, n2 = 1.33;
    const Fresnel f0 = fresnel(n1, n2, 0.0);
    const double r0 = std::pow((n1 - n2) / (n1 + n2), 2);
    CHECK_ABS(f0.Rs, r0, 1e-14);
    CHECK_ABS(f0.Rp, r0, 1e-14);
    // Reflexión total por encima del ángulo crítico.
    const double tc = std::asin(n2 / n1);
    CHECK_ABS(fresnel(n1, n2, tc + 1e-3).R(), 1.0, 1e-12);
    CHECK(fresnel(n1, n2, tc - 1e-2).R() < 0.9);
    // Ángulo de Brewster: Rp = 0.
    CHECK_ABS(fresnel(n1, n2, std::atan(n2 / n1)).Rp, 0.0, 1e-20);
    // Conservación de la energía en transmisión (aire→vidrio).
    const auto T = fresnelTransmission(1.0, 1.5, 0.6);
    const Fresnel f = fresnel(1.0, 1.5, 0.6);
    CHECK_ABS(T[0] + f.Rs, 1.0, 1e-14);
    CHECK_ABS(T[1] + f.Rp, 1.0, 1e-14);
    CHECK(fresnelTransmission(1.78, 1.0, 0.7)[0] == 0.0);
    // Muestra absorbente: reflexión total atenuada (R < 1 por encima de θc) y R(θ) continua.
    const double ra = fresnel(n1, {n2, 1e-3}, tc + 0.05).R();
    CHECK(ra < 1.0 && ra > 0.98);
    CHECK_ABS(fresnel(n1, {n2, 1e-6}, tc + 1e-4).R(), fresnel(n1, {n2, 1e-6}, tc - 1e-4).R(), 0.1);
}

// ---- instrumento y geometría ---------------------------------------------------------------
TEST(diseno_centra_el_rango) {
    const Instrument in = defaultInstrument();
    const double l0 = in.lambda0_um();
    const double p1 = in.indexToPixel(in.n_min, l0, 20), p2 = in.indexToPixel(in.n_max, l0, 20);
    // El rango ocupa el 90 % del sensor y está centrado.
    CHECK_ABS((p2 - p1) / in.sensor.pixels, 0.9, 0.01);
    CHECK_ABS(0.5 * (p1 + p2), in.sensor.p0(), 0.02 * in.sensor.pixels);
    CHECK(p1 < p2);  // el píxel crece con n
    for (const char* sensor : {"TCD1304", "ILX554B", "TSL1401"}) {
        DesignRequest r;
        r.sensor = sensor;
        const Instrument d = designInstrument(r);
        CHECK(d.sensor.model == sensor);
        CHECK(std::isfinite(d.indexToPixel(1.40, l0, 20)));
    }
    DesignRequest bad;
    bad.n_max = 1.80;
    CHECK_THROWS(designInstrument(bad));
}

TEST(mapa_pixel_indice_inverso) {
    const Instrument in = defaultInstrument();
    const double l0 = in.lambda0_um();
    for (double n = 1.30; n <= 1.54; n += 0.01) CHECK_ABS(in.pixelToIndex(in.indexToPixel(n, l0, 20), l0, 20), n, 1e-12);
    // Fórmula clásica de Abbe: n = sin β √(n_p² − sin² ψ) + cos β sin ψ.
    const double np = in.prismIndex(l0, 20), b = in.beta();
    for (double px : {10.0, 900.0, 1823.5, 3000.0}) {
        const double psi = in.pixelToExitAngle(px);
        const double abbe = std::sin(b) * std::sqrt(np * np - std::sin(psi) * std::sin(psi)) + std::cos(b) * std::sin(psi);
        CHECK_ABS(in.pixelToIndex(px, l0, 20), abbe, 1e-12);
    }
}

TEST(json_instrumento) {
    const Instrument a = defaultInstrument();
    const Instrument b = Instrument::fromJson(json::parse(json::dump(a.toJson())));
    CHECK(json::dump(a.toJson()) == json::dump(b.toJson()));
    // Configuración parcial: el resto viene del diseño de referencia.
    const Instrument c = Instrument::fromJson(json::parse(R"({"lente": {"desenfoque_px": 2.5}})"));
    CHECK_ABS(c.lens.blur_px, 2.5, 0);
    CHECK_ABS(c.lens.focal_mm, a.lens.focal_mm, 0);
    CHECK_THROWS(Instrument::fromJson(json::parse(R"({"prisma": {"vidrio": "XX"}})")));
}

TEST(trazado_coincide_con_modelo_analitico) {
    const Instrument in = defaultInstrument();
    const auto rep = checkVignetting(in, in.lambda0_um(), 20.0);
    CHECK_ABS(rep.max_pixel_error, 0.0, 1e-8);
    CHECK_ABS(rep.worst_fraction, 1.0, 0);  // sin viñeteo en el diseño de referencia
    // Un prisma demasiado bajo hace que parte de los rayos salgan por la base.
    Instrument low = in;
    low.prism.height_mm = 2.0;
    CHECK(checkVignetting(low, in.lambda0_um(), 20.0).worst_fraction < 1.0);
    const auto g = layoutJson(in, in.lambda0_um(), 20.0);
    CHECK(g.at("rayos").items().size() == 3);
    for (const auto& r : g.at("rayos").items()) CHECK(r.getString("estado", "") == "sensor");
}

// ---- simulador -----------------------------------------------------------------------------
TEST(simulador_referencia_y_borde) {
    const Instrument in = defaultInstrument();
    const Simulator sim(in);
    const auto air = sim.irradiance(AirSample{}, {});
    double mx = 0;
    for (double v : air) mx = std::max(mx, v);
    CHECK_ABS(mx, 1.0, 1e-12);
    // El cociente ideal es ~1 a la derecha del borde (reflexión total) y < 1 a la izquierda.
    const WaterSample w;
    const auto r = sim.idealRatio(w, {});
    const double pe = in.indexToPixel(w.nD(20), in.lambda0_um(), 20);
    CHECK(r[static_cast<std::size_t>(pe + 80)] > 0.999);
    CHECK(r[static_cast<std::size_t>(pe - 80)] < 0.8);
    // Sin ruido, el perfil es determinista; con ruido cambia con la semilla.
    const auto a1 = acquire(sim, w, {}, false, 1), a2 = acquire(sim, w, {}, false, 2);
    CHECK(a1.P.adu == a2.P.adu);
    const auto b1 = acquire(sim, w, {}, true, 1), b2 = acquire(sim, w, {}, true, 2);
    CHECK(b1.P.adu != b2.P.adu);
    for (double v : b1.R.adu) CHECK(v >= 0 && v <= 4095);
}

TEST(borde_sintetico_subpixel) {
    // Escalón suavizado (erf) en 100,37: el gradiente lo localiza con error subpíxel.
    Ratio r;
    for (int i = 0; i < 200; ++i) {
        r.r.push_back(0.3 + 0.7 * 0.5 * (1 + std::erf((i - 100.37) / (std::sqrt(2.0) * 3.0))));
        r.valid.push_back(1);
    }
    const Edge g = findEdgeGradient(r, 1.5);
    CHECK(g.ok);
    CHECK_ABS(g.pixel, 100.37, 0.05);
    const Edge t = findEdgeThreshold(r, 1.5);
    CHECK(t.ok);
    CHECK_ABS(t.pixel, 100.37, 0.05);
    CHECK_ABS(t.low, 0.3, 0.01);
    CHECK_ABS(t.high, 1.0, 0.01);
    Ratio flat;
    flat.r.assign(100, 1.0);
    flat.valid.assign(100, 1);
    CHECK(!findEdgeGradient(flat, 2.0).ok);
}

TEST(medida_modelo_exacta_sin_ruido) {
    const Instrument in = defaultInstrument();
    const Simulator sim(in);
    const Refractometer rf(in);
    AnalysisOptions o;
    o.method = EdgeMethod::Model;
    for (double n : {1.31, 1.40, 1.48, 1.53}) {
        const AbbeSample s(n, 55.0, 0.0);
        const auto a = acquire(sim, s, {}, false, 1);
        const Reading r = rf.analyze(a.P, a.R, a.D, {}, o);
        CHECK(r.ok);
        CHECK_ABS(r.n_T, n, 2e-6);
    }
}

TEST(gradiente_sesgo_constante_que_calibra_un_patron) {
    // El gradiente tiene un sesgo casi constante (ensanchamiento espectral): con un único patrón
    // (agua) se corrige en todo el rango a mejor que 1·10⁻⁴.
    const Instrument in = defaultInstrument();
    const Simulator sim(in);
    std::vector<Standard> st(1);
    st[0].sample = makeSample("agua");
    st[0].conditions = {20, 20};
    const auto a = acquire(sim, *st[0].sample, {}, false, 1);
    st[0].profile = a.P;
    st[0].reference = a.R;
    st[0].dark = a.D;
    const auto cal = calibrate(in, st, {});
    CHECK_ABS(cal.after_n[0], 0.0, 1e-8);
    const Refractometer rf(cal.instrument);
    for (double n : {1.36, 1.45, 1.52}) {
        const AbbeSample s(n, 55.0, 0.0);
        const auto b = acquire(sim, s, {}, false, 1);
        CHECK_ABS(rf.analyze(b.P, b.R, b.D, {}, {}).n_T, n, 1e-4);
    }
}

TEST(calibracion_recupera_errores_de_fabricacion) {
    const Instrument nominal = defaultInstrument();
    Instrument real = nominal;
    real.sensor.center_px = nominal.sensor.p0() + 3.0;
    real.prism.beta_deg += 0.04;
    real.lens.focal_mm *= 1.004;
    const Simulator sim(real);
    std::vector<Standard> st;
    std::uint64_t seed = 10;
    for (const char* spec : {"agua", "sacarosa:30", "sacarosa:60", "n:1.51"}) {
        Standard s;
        s.sample = makeSample(spec);
        s.conditions = {20, 20};
        const auto a = acquire(sim, *s.sample, s.conditions, false, seed++);
        s.profile = a.P;
        s.reference = a.R;
        s.dark = a.D;
        st.push_back(s);
    }
    for (EdgeMethod m : {EdgeMethod::Gradient, EdgeMethod::Model}) {
        AnalysisOptions o;
        o.method = m;
        const auto cal = calibrate(nominal, st, o);
        CHECK(cal.parameters.size() == 3);  // 4 patrones ⇒ p0, f y β
        CHECK(std::fabs(cal.before_n[0]) > 1e-4);  // sin calibrar el error es grande
        CHECK(cal.rms_after < (m == EdgeMethod::Model ? 2e-6 : 3e-5));
        const Refractometer rf(cal.instrument);
        for (double n : {1.32, 1.46, 1.535}) {
            const AbbeSample s(n, 55.0, 0.0);
            const auto b = acquire(sim, s, {}, false, 1);
            const double tol = (m == EdgeMethod::Model) ? 1e-5 : 1e-4;
            CHECK_ABS(rf.analyze(b.P, b.R, b.D, {}, o).n_T, n, tol);
        }
        if (m == EdgeMethod::Model) {
            // El ajuste del modelo se acerca a la geometría real (p0 y β están casi correlacionados).
            CHECK_ABS(cal.instrument.sensor.p0(), real.sensor.p0(), 1.0);
            CHECK_ABS(cal.instrument.lens.focal_mm, real.lens.focal_mm, 0.05);
            CHECK_ABS(cal.instrument.prism.beta_deg, real.prism.beta_deg, 5e-3);
        }
    }
}

TEST(atc_agua_y_sacarosa) {
    const Instrument in = defaultInstrument();
    const Simulator sim(in);
    const Refractometer rf(in);
    AnalysisOptions o;
    o.method = EdgeMethod::Model;
    for (const char* spec : {"agua", "sacarosa:20"}) {
        const auto s = makeSample(spec);
        for (double T : {12.0, 28.0, 35.0}) {
            const Conditions c{T, T};
            const auto a = acquire(sim, *s, c, false, 1);
            const Reading r = rf.analyze(a.P, a.R, a.D, c, o);
            CHECK_ABS(r.n_T, s->index(in.lambda0_um(), T).real(), 3e-6);
            CHECK_ABS(r.n_20, s->index(in.lambda0_um(), 20).real(), 3e-6);
        }
    }
    // °Brix: 20 °Bx medidos a 30 °C con ATC.
    const SucroseSample s(20.0);
    const Conditions c{30, 30};
    const auto a = acquire(sim, s, c, false, 1);
    CHECK_ABS(rf.analyze(a.P, a.R, a.D, c, o).brix, 20.0, 0.01);
}

TEST(ruido_repetibilidad_razonable) {
    const Instrument in = defaultInstrument();
    const Simulator sim(in);
    const Refractometer rf(in);
    AnalysisOptions o;
    o.method = EdgeMethod::Model;
    const WaterSample w;
    std::vector<double> v;
    for (std::uint64_t k = 0; k < 12; ++k) {
        const auto a = acquire(sim, w, {}, true, 100 + k);
        v.push_back(rf.analyze(a.P, a.R, a.D, {}, o).n_T);
    }
    double m = 0, s = 0;
    for (double x : v) m += x;
    m /= v.size();
    for (double x : v) s += (x - m) * (x - m);
    s = std::sqrt(s / (v.size() - 1));
    CHECK(s < 2e-5);
    CHECK_ABS(m, w.nD(20), 2e-5);
}

TEST(numerica_brent_y_lm) {
    const auto b = brentMinimize([](double x) { return (x - 1.2345) * (x - 1.2345) + 3; }, 0, 5);
    CHECK_ABS(b.x, 1.2345, 1e-8);
    // Ajuste exponencial y = a·exp(−k·t).
    std::vector<double> t, y;
    for (int i = 0; i < 20; ++i) {
        t.push_back(i * 0.2);
        y.push_back(2.5 * std::exp(-0.7 * t.back()));
    }
    const auto lm = levenbergMarquardt(
        [&](const std::vector<double>& p) {
            std::vector<double> r;
            for (std::size_t i = 0; i < t.size(); ++i) r.push_back(p[0] * std::exp(-p[1] * t[i]) - y[i]);
            return r;
        },
        {1.0, 0.2}, {1e-6, 1e-6});
    CHECK_ABS(lm.x[0], 2.5, 1e-6);
    CHECK_ABS(lm.x[1], 0.7, 1e-6);
    const auto x = solveLinear({{2, 1}, {1, 3}}, {3, 5});
    CHECK_ABS(x[0], 0.8, 1e-14);
    CHECK_ABS(x[1], 1.4, 1e-14);
}

// ---- modelos caseros (diseño exportado del CAD) ---------------------------------------------------
namespace {
const std::string kM1 = std::string(ORTMK_SOURCE_DIR) + "/../modelos/M1_minimo/diseno.json";

DesignPart rect(const std::string& role, const std::string& mat, double x0, double z0, double x1, double z1, double depth) {
    DesignPart p;
    p.name = role;
    p.role = role;
    p.material = mat;
    p.depth_mm = depth;
    p.polygons = {{{x0, z0}, {x1, z0}, {x1, z1}, {x0, z1}}};
    return p;
}
}  // namespace

TEST(diseno_json_y_poligonos) {
    Design d;
    d.parts.push_back(rect("base", "aluminio", 0, 0, 10, 4, 20));
    d.laser.origin = {-50, 0};
    d.laser.direction = {1, 0};
    d.screen.origin = {50, 0};
    d.screen.direction = {0, 1};
    const Design e = Design::fromJson(json::parse(json::dump(d.toJson())));
    CHECK(e.parts.size() == 1);
    CHECK_ABS(e.parts[0].area_mm2(), 40.0, 1e-12);
    CHECK(e.parts[0].contains({5, 2}));
    CHECK(!e.parts[0].contains({11, 2}));
    CHECK_ABS(polygonArea(e.parts[0].polygons[0]), 40.0, 1e-12);
    CHECK_ABS(distanceToBoundary(e.parts[0].polygons[0], {5, 2}), 2.0, 1e-12);
    CHECK_THROWS(e.require("prisma"));
}

TEST(m1_optica_borde_en_el_angulo_critico) {
    const LaserRefractometer lr(Design::load(kM1));
    for (const char* spec : {"agua", "sacarosa:20", "sacarosa:50"}) {
        const SamplePtr s = makeSample(spec);
        const LaserResult r = lr.simulate(*s, 20, 20, 2001, 0);
        CHECK(std::isfinite(r.edge_s));
        CHECK_ABS(std::sin(r.theta_c_deg * kDeg), r.n_sample / r.n_prism, 1e-12);
        // Inversa del mapa pantalla ↔ índice.
        CHECK_ABS(lr.indexForScreen(r.edge_s, r.lambda_nm, 20), r.n_sample, 2e-6);
        CHECK(r.n_min < 1.33 && r.n_max > 1.45);
        CHECK(r.edge_blur_mm < 0.5);
    }
    // Más índice ⇒ el borde se desplaza hacia s mayores.
    CHECK(lr.screenForIndex(1.40, 650, 20) > lr.screenForIndex(1.35, 650, 20));
}

TEST(m1_regla_cero_con_agua) {
    const LaserRefractometer lr(Design::load(kM1));
    const double sw = lr.screenForIndex(makeSample("agua")->index(0.65, 22).real(), 650, 22);
    const double ss = lr.screenForIndex(makeSample("sacarosa:15")->index(0.65, 22).real(), 650, 22);
    RulerCalibration cal;
    cal.has_water = true;
    cal.water = {sw + 0.7, 22};  // la regla está corrida 0,7 mm: el cero con agua lo corrige
    const RulerResult w = interpretRuler(lr, {sw + 0.7, 22}, cal);
    CHECK_ABS(w.nD20, waterIndex(kSodiumD_um, 20), 1e-6);
    const RulerResult r = interpretRuler(lr, {ss + 0.7, 22}, cal);
    CHECK_ABS(r.brix, 15.0, 0.15);  // ATC con el coeficiente del agua y dispersión del agua
}

TEST(m1_incertidumbre_dominada_por_la_lectura) {
    const LaserRefractometer lr(Design::load(kM1));
    const UncertaintyBudget b = uncertaintyBudget(lr, *makeSample("sacarosa:20"), 22, 0.5);
    CHECK(b.u_n > 3e-4 && b.u_n < 3e-3);
    CHECK_ABS(b.U_n, 2 * b.u_n, 1e-15);
    double s2 = 0;
    for (const auto& i : b.items) s2 += i.u_n * i.u_n;
    CHECK_ABS(std::sqrt(s2), b.u_n, 1e-15);
}

TEST(termico_aislado_conserva_energia_y_equilibra) {
    Design d;
    d.parts.push_back(rect("prisma", "N-BK7", -10, -8, 10, 0, 20));
    d.parts.push_back(rect("base", "aluminio", -10, 0, 10, 4, 20));
    ThermalScenario sc;
    sc.h_conv = 0;
    sc.radiation = false;
    sc.evaporation = false;
    sc.T_initial["prisma"] = 30;
    sc.T_initial["base"] = 10;
    sc.duration_s = 4000;
    sc.dt_s = 2;
    sc.dx_mm = 0.5;
    sc.snapshots = 3;
    const ThermalResult r = simulateThermal(d, sc);
    const double C1 = r.parts[0].heat_capacity_J_K, C2 = r.parts[1].heat_capacity_J_K;
    const double Teq = (30 * C1 + 10 * C2) / (C1 + C2);
    const std::size_t L = r.t.size() - 1;
    CHECK_ABS(r.part_mean_T[0][L], Teq, 2e-3);
    CHECK_ABS(r.part_mean_T[1][L], Teq, 2e-3);
    CHECK_ABS(r.part_stored_J[0][L] + r.part_stored_J[1][L], 0.0, 1e-6);
    CHECK_ABS(r.balance_J[L], 0.0, 1e-6);
    // Capacidades calorífica: ρ c V.
    CHECK_ABS(C1, 2510 * 858 * (20e-3 * 8e-3 * 20e-3), 1e-9);
    // Al principio el calor va del prisma (caliente) a la base.
    CHECK(r.flows.size() == 1 && r.flows[0].W[1] > 0);
}

TEST(termico_estacionario_con_conveccion) {
    // Placa de 1 mm calentada con 0,1 W: en estacionario la potencia sale toda por convección.
    Design d;
    d.parts.push_back(rect("base", "aluminio", -20, 0, 20, 2, 30));
    ThermalScenario sc;
    sc.radiation = false;
    sc.evaporation = false;
    sc.h_conv = 10;
    sc.duration_s = 20000;
    sc.dt_s = 20;
    sc.dx_mm = 0.5;
    sc.snapshots = 2;
    HeatSource h;
    h.type = "potencia";
    h.role = "base";
    h.value = 0.1;
    sc.sources.push_back(h);
    const ThermalResult r = simulateThermal(d, sc);
    const std::size_t L = r.t.size() - 1;
    // Área expuesta: arriba y abajo (40×30), extremos (2×30) y caras ±y de la sección (40×2).
    const double A = (2 * 40 * 30 + 2 * 2 * 30 + 2 * 40 * 2) * 1e-6;
    CHECK_ABS(r.part_conv_W[0][L], 0.1, 1e-3);
    CHECK_ABS(r.part_mean_T[0][L] - sc.T_ambient, 0.1 / (10 * A), 2e-3);
    CHECK_ABS(r.balance_J[L], 0.0, 1e-4);
}

TEST(termico_m1_muestra_fria_se_calienta) {
    ThermalScenario sc;
    sc.sample = "sacarosa:12";
    sc.T_sample0 = 8;
    sc.duration_s = 300;
    sc.dt_s = 1;
    sc.dx_mm = 0.5;
    sc.snapshots = 4;
    const ThermalResult r = simulateThermal(Design::load(kM1), sc);
    const std::size_t L = r.t.size() - 1;
    CHECK(r.T_contact[0] < 10 && r.T_contact[L] > 18);
    CHECK(r.T_contact[L] < sc.T_ambient);
    CHECK(r.snapshots.size() == 4);
    CHECK(std::fabs(r.balance_J[L]) < 1e-5);
    CHECK_ABS(r.brix_true, 12.0, 1e-6);
    CHECK(std::fabs(r.brix_est[0] - 12.0) > 0.3);  // al principio el termómetro miente
    CHECK(std::fabs(r.brix_est[L] - 12.0) < 0.1);
}

TEST(anclaje_de_dm_enfria_la_placa_y_cierra_el_balance) {
    // Placa calentada con 0,1 W y pegada por su cara trasera (y) a un panel de DM: en estacionario, lo que
    // sale por convección de la placa más lo que pasa al panel es la potencia, y el panel pierde al aire
    // lo que recibe. Con el panel la placa queda más fría.
    Design d;
    d.parts.push_back(rect("base", "aluminio", -20, 0, 20, 4, 30));
    DesignAnchor an;
    an.name = "Panel";
    an.role = "panel";
    an.material = "madera_MDF";
    an.volume_mm3 = 100.0 * 80.0 * 6.0;
    an.air_area_mm2 = 2 * 100.0 * 80.0;
    an.thickness_mm = 6;
    DesignAnchorContact ct;
    ct.role = "base";
    ct.area_mm2 = 40.0 * 4.0;
    ct.x0 = -20;
    ct.z0 = 0;
    ct.x1 = 20;
    ct.z1 = 4;
    an.contacts.push_back(ct);
    d.anchors.push_back(an);
    d.laser.origin = {-80, -40};
    d.laser.direction = {1, 0};
    d.screen.origin = {80, -40};
    d.screen.direction = {0, 1};
    ThermalScenario sc;
    sc.radiation = false;
    sc.evaporation = false;
    sc.h_conv = 10;
    sc.duration_s = 60000;
    sc.dt_s = 20;
    sc.dx_mm = 0.5;
    sc.snapshots = 2;
    HeatSource h;
    h.type = "potencia";
    h.role = "base";
    h.value = 0.1;
    sc.sources.push_back(h);
    // Ida y vuelta del diseño con el anclaje.
    const Design d2 = Design::fromJson(d.toJson());
    CHECK(d2.anchors.size() == 1 && d2.anchors[0].contacts.size() == 1);
    CHECK_ABS(d2.anchors[0].contacts[0].area_mm2, 160.0, 1e-9);
    const ThermalResult r = simulateThermal(d2, sc);
    const std::size_t L = r.t.size() - 1;
    CHECK(r.anchors.size() == 1);
    const auto& a = r.anchors[0];
    CHECK(a.W_last > 0);
    CHECK_ABS(a.W_last, a.G_air_W_K * (a.T_last - sc.T_ambient), 2e-4);
    CHECK_ABS(r.part_conv_W[0][L] + a.W_last, 0.1, 1e-3);
    CHECK(std::fabs(r.balance_J[L]) < 1e-3);
    sc.anchors = false;
    const ThermalResult r0 = simulateThermal(d2, sc);
    CHECK(r.part_mean_T[0][L] < r0.part_mean_T[0][r0.t.size() - 1] - 0.05);
}

// ---- M2: sensor de línea, PID con Peltier, puentes 3D y mejillas -----------------------------------
namespace {
const std::string kM2 = std::string(ORTMK_SOURCE_DIR) + "/../modelos/M2_intermedio/diseno.json";
}

TEST(m2_diseno_detector_y_control_ida_y_vuelta) {
    const Design d = Design::load(kM2);
    CHECK(d.detector.present && d.control.present);
    CHECK(d.detector.pixels == 3648);
    CHECK_ABS(d.screen.length_mm, 3648 * 0.008, 1e-6);  // la línea activa hace de pantalla
    const Design e = Design::fromJson(json::parse(json::dump(d.toJson())));
    CHECK(e.detector.present && e.detector.frames == d.detector.frames && e.detector.speckle_varies == d.detector.speckle_varies);
    CHECK(e.control.actuator == "peltier");
    CHECK_ABS(e.control.p_min_W, d.control.p_min_W, 1e-12);
    CHECK_ABS(e.dispersion_prior, d.dispersion_prior, 1e-12);
}

TEST(m2_detector_encuentra_el_borde_con_ruido) {
    const LaserRefractometer lr(Design::load(kM2));
    for (const char* spec : {"agua", "sacarosa:40"}) {
        const SamplePtr s = makeSample(spec);
        const DetectorResult r = simulateDetector(lr, *s, 20, 20, 40, 7);
        CHECK(r.ok);
        CHECK(r.failures == 0);
        CHECK(std::fabs(r.edge_ideal_px - r.edge_true_px) < 5);  // sesgo del método: unos pocos píxeles
        CHECK(r.edge_std_px < 2.0);
        CHECK(std::fabs(r.dn_dpx) * r.edge_std_px < 1e-4);
    }
    // Sin moteado y sin ruido de lectura, el ruido de disparo solo deja décimas de píxel.
    Design d = Design::load(kM2);
    d.detector.speckle_contrast = 0;
    const DetectorResult q = simulateDetector(LaserRefractometer(d), *makeSample("sacarosa:20"), 20, 20, 40, 3);
    CHECK(q.ok && q.edge_std_px < 0.3);
}

TEST(m2_incertidumbre_mucho_menor_que_m1) {
    const UncertaintyBudget b2 = uncertaintyBudget(LaserRefractometer(Design::load(kM2)), *makeSample("sacarosa:20"), 20, 0.7);
    const UncertaintyBudget b1 = uncertaintyBudget(LaserRefractometer(Design::load(kM1)), *makeSample("sacarosa:20"), 22, 0.5);
    CHECK(b2.U_brix < 0.3);
    CHECK(b1.U_brix > 5 * b2.U_brix);
}

TEST(m2_pid_peltier_lleva_la_placa_a_la_consigna) {
    ThermalScenario sc;
    sc.T_ambient = 26;
    sc.T_sample0 = 26;
    sc.duration_s = 900;
    sc.dt_s = 1.0;
    sc.dx_mm = 0.6;
    sc.snapshots = 2;
    sc.sample = "agua";
    sc.clamps["prisma"] = "base";
    // Pasta térmica en las uniones de la Peltier (sin ella la cara caliente no evacua el calor).
    sc.contact_resistance["base|peltier"] = 2e-5;
    sc.contact_resistance["peltier|disipador"] = 2e-5;
    sc.contact_resistance["base|termometro"] = 2e-5;
    HeatSource sink;
    sink.type = "temperatura";
    sink.role = "disipador";
    sink.value = 28;
    sc.sources.push_back(sink);
    const Design d = Design::load(kM2);
    const ThermalResult r = simulateThermal(d, sc);
    const std::size_t L = r.t.size() - 1;
    CHECK(!r.control_W.empty());
    CHECK_ABS(r.T_reading[L], d.control.setpoint_C, 0.1);  // el PID lleva la NTC a la consigna
    CHECK(r.T_contact[L] < 21.5);                          // y la cara de medida la sigue de cerca
    CHECK(r.control_mean_last_W < 0);                       // enfriando: el ambiente está más caliente
    CHECK(r.control_peak_W <= std::max(d.control.p_max_W, -d.control.p_min_W) + 1e-9);
    CHECK(std::fabs(r.balance_J[L]) < 1e-4);
}

TEST(m2_peltier_fisica_disipador_y_electronica) {
    // Modelo físico del módulo + disipador con resistencia térmica + calor de la electrónica.
    ThermalScenario sc;
    sc.T_ambient = 28;
    sc.T_sample0 = 28;
    sc.duration_s = 600;
    sc.dt_s = 1.0;
    sc.dx_mm = 0.6;
    sc.snapshots = 2;
    sc.sample = "agua";
    sc.clamps["prisma"] = "base";
    sc.contact_resistance["base|peltier"] = 2e-5;
    sc.contact_resistance["peltier|disipador"] = 2e-5;
    sc.contact_resistance["base|termometro"] = 2e-5;
    HeatSource sink;
    sink.type = "disipador";
    sink.role = "disipador";
    sink.value = 2.0;
    sc.sources.push_back(sink);
    const Design d = Design::load(kM2);
    CHECK(d.control.tec_imax_A > 0);
    const ThermalResult r0 = simulateThermal(d, sc);
    const std::size_t L = r0.t.size() - 1;
    CHECK(std::fabs(r0.balance_J[L]) < 1e-3);                 // la energía cuadra con el disipador y el módulo
    CHECK(r0.control_elec_mean_last_W > 0 && r0.control_cop_last > 0.5);
    CHECK(r0.sink_T_last_C > sc.T_ambient);                    // el disipador se calienta con lo que saca
    CHECK(r0.control_I_peak_A <= d.control.tec_imax_A + 1e-9);
    // Con la electrónica calentando el aire, la Peltier tiene que trabajar más.
    sc.electronics = {{"placas", 1.5}};
    sc.air_rise_K_W = 1.0;
    const ThermalResult r1 = simulateThermal(d, sc);
    CHECK_ABS(r1.T_air_last_C, sc.T_ambient + 1.5 + r1.driver_loss_mean_last_W, 0.2);
    CHECK(r1.control_elec_mean_last_W > r0.control_elec_mean_last_W);
}

const std::string kM3 = std::string(ORTMK_SOURCE_DIR) + "/../modelos/M3_completo/diseno.json";

TEST(m3_montura_termostatada_con_electronica) {
    // Escenario del M3: 28 °C, muestra de nevera, electrónica y disipador; la Pt100 se queda en la consigna.
    ThermalScenario sc = ThermalScenario::fromJson(json::parseFile(std::string(ORTMK_SOURCE_DIR) + "/../modelos/M3_completo/escenario_m3.json"));
    sc.electronics = {{"placas", 0.5}};
    sc.dt_s = 1.0;
    sc.dx_mm = 0.6;
    sc.snapshots = 2;
    const Design d = Design::load(kM3);
    CHECK(d.control.present && d.control.tec_imax_A > 0);
    const ThermalResult r = simulateThermal(d, sc);
    const std::size_t L = r.t.size() - 1;
    CHECK_ABS(r.T_reading[L], 20.0, 0.05);
    CHECK_ABS(r.T_contact[L], 20.0, 0.2);
    CHECK(r.control_saturated_frac < 0.05);
    CHECK(std::fabs(r.balance_J[L]) < 1e-3);
}

TEST(puentes_3d_unen_las_mitades_de_la_placa) {
    // Placa partida por un hueco de 18 mm con una mitad caliente: con el puente se igualan.
    Design d;
    DesignPart b = rect("base", "aluminio", -30, 0, 30, 6, 40);
    b.polygons = {{{-30, 0}, {-9, 0}, {-9, 6}, {-30, 6}}, {{9, 0}, {30, 0}, {30, 6}, {9, 6}}};
    b.extent_y_mm = 40;
    d.parts.push_back(b);
    d.parts.push_back(rect("muestra", "agua", -9, 0, 9, 4, 14));
    d.laser.origin = {-80, -40};
    d.laser.direction = {1, 0};
    d.screen.origin = {80, -40};
    d.screen.direction = {0, 1};
    ThermalScenario sc;
    sc.T_ambient = 20;
    sc.duration_s = 300;
    sc.dt_s = 1;
    sc.dx_mm = 0.5;
    sc.snapshots = 2;
    sc.evaporation = false;
    HeatSource hot;
    hot.type = "potencia";
    hot.role = "base";
    hot.has_region = true;
    hot.x0 = 9;
    hot.x1 = 30;
    hot.z0 = 0;
    hot.z1 = 6;
    hot.value = 1.0;
    sc.sources.push_back(hot);
    const auto spread = [&](bool bridges) {
        sc.bridges_3d = bridges;
        const ThermalResult r = simulateThermal(d, sc);
        const auto& T = r.snapshots.back();
        const auto at = [&](double x, double z) {
            const int i = static_cast<int>((x - r.x0) / r.dx), j = static_cast<int>((z - r.z0) / r.dx);
            return T[j * r.nx + i];
        };
        return at(20, 3) - at(-20, 3);
    };
    const double without = spread(false), with = spread(true);
    CHECK(without > 3.0);
    CHECK(with < 0.5 * without);
}

TEST(m3_presupuesto_instrumento_de_referencia) {
    InstrumentBudgetOptions o;
    o.calibrations = 4;
    o.repeats = 10;
    const UncertaintyBudget b = instrumentUncertaintyBudget(defaultInstrument(), *makeSample("sacarosa:20"), o);
    CHECK(b.items.size() == 8);  // 7 + presión de la sala
    CHECK(b.U_brix > 0.005 && b.U_brix < 0.1);
    for (const auto& i : b.items) CHECK(std::isfinite(i.u_n));
    // Medir lejos de 20 °C añade el término de la ATC.
    o.T_C = 30;
    const UncertaintyBudget c = instrumentUncertaintyBudget(defaultInstrument(), *makeSample("sacarosa:20"), o);
    CHECK(c.items[4].u_n > 1e-5);
}

TEST(dn_dT_del_N_SF11_como_la_hoja_de_Schott) {
    // Hoja de datos: Δn_abs/ΔT = 0,8·10⁻⁶/K (línea e, +20/+40 °C) y −0,5·10⁻⁶/K (−40/−20 °C).
    const Glass& g = glassByName("N-SF11");
    const double e = 0.5460740;
    CHECK(std::fabs((g.index(e, 40) - g.index(e, 20)) / 20 - 0.8e-6) < 0.1e-6);
    CHECK(std::fabs((g.index(e, -20) - g.index(e, -40)) / 20 + 0.5e-6) < 0.1e-6);
}

TEST(m3_sensor_de_linea_del_instrumento) {
    const Instrument in = defaultInstrument();
    const auto s = makeSample("sacarosa:20");
    // Método del modelo: sin sesgo y con σ(n) del orden de 10⁻⁶ al promediar 16 lecturas.
    const DetectorResult m = simulateInstrumentDetector(in, *s, 20, 20, 20, 16, AnalysisOptions{EdgeMethod::Model});
    CHECK(m.ok && m.failures == 0);
    CHECK(std::fabs(m.edge_ideal_px - m.edge_true_px) < 0.05);
    CHECK(std::fabs(m.n_mean - m.n_true) < 1e-5);
    CHECK(m.n_std > 2e-7 && m.n_std < 1e-5);
    CHECK(std::fabs(m.brix_mean - 20) < 0.01);
    CHECK(m.ratio_ideal.size() == 3648u && m.ratio_noisy.size() == 3648u);
    // El gradiente tiene sesgo (lo cancela la calibración) y más ruido.
    const DetectorResult g = simulateInstrumentDetector(in, *s, 20, 20, 20, 16, AnalysisOptions{EdgeMethod::Gradient});
    CHECK(g.ok && std::fabs(g.edge_ideal_px - g.edge_true_px) > 1.0 && g.n_std > m.n_std);
    // Promediar menos lecturas aumenta σ(n) (≈ √16 = 4 veces).
    const DetectorResult u = simulateInstrumentDetector(in, *s, 20, 20, 20, 1, AnalysisOptions{EdgeMethod::Model});
    CHECK(u.n_std > 2 * m.n_std);
    // Un índice fuera del rango del sensor no da medida.
    CHECK(!simulateInstrumentDetector(in, *makeSample("n:1.60"), 20, 20, 5).ok);
}

TEST(presion_indice_del_aire_y_compresibilidad) {
    // Aire estándar: coincide con Ciddor; más presión ⇒ más índice; Bogotá ≈ 74 kPa.
    CHECK_ABS(airIndexAt(kSodiumD_um, 15.0, kStandardPressure_Pa), airIndex(kSodiumD_um), 1e-12);
    CHECK(airIndexdP(kSodiumD_um, 20, kStandardPressure_Pa) > 2.5e-9 && airIndexdP(kSodiumD_um, 20, kStandardPressure_Pa) < 2.9e-9);
    CHECK(airIndexdT(kSodiumD_um, 20, kStandardPressure_Pa) < 0);
    CHECK_ABS(pressureAtAltitude(2600) / 1000, 74.0, 1.5);
    // Agua: dn/dP ≈ 1,5·10⁻⁵ por bar; el etanol es más compresible.
    const WaterSample w;
    const double kw = liquidCompressibility(w);
    CHECK_ABS(kw, 4.59e-10, 1e-12);
    CHECK_ABS(indexPressureCoefficient(1.333, kw) * 1e5, 1.5e-5, 0.2e-5);
    CHECK(liquidCompressibility(*makeSample("etanol:96")) > 2 * kw);
    // M3: la salida es casi normal y el aire apenas mueve la lectura (c_aire ≈ 0,07).
    const double c = instrumentAirCoupling(defaultInstrument(), 1.3638);
    CHECK(c > 0.02 && c < 0.2);
}

TEST(presion_en_el_presupuesto_del_m3) {
    InstrumentBudgetOptions o;
    o.calibrations = 3;
    o.repeats = 5;
    const auto s = makeSample("sacarosa:20");
    const auto term = [](const UncertaintyBudget& b, const std::string& start) {
        for (const auto& i : b.items)
            if (i.name.rfind(start, 0) == 0) return i.u_n;
        return -1.0;
    };
    const UncertaintyBudget sin = instrumentUncertaintyBudget(defaultInstrument(), *s, o);
    o.pressure.barometer = true;
    const UncertaintyBudget con = instrumentUncertaintyBudget(defaultInstrument(), *s, o);
    const double a = term(sin, "presión y temperatura de la sala"), b = term(con, "presión y temperatura de la sala");
    CHECK(a > 0 && b > 0 && b < a / 3);
    CHECK(a < 1e-6);  // celda abierta: mucho menor que u(n) ≈ 1,4·10⁻⁵
    // Celda cerrada sin sensor con 1 bar de sobrepresión: el término de la muestra es del orden de 10⁻⁵.
    o.pressure.sealed = true;
    o.pressure.sample_gauge_hPa = 1000;
    const UncertaintyBudget cerrada = instrumentUncertaintyBudget(defaultInstrument(), *s, o);
    CHECK(term(cerrada, "presión de la muestra") > 5e-6);
    o.pressure.sample_sensor = true;
    CHECK(term(instrumentUncertaintyBudget(defaultInstrument(), *s, o), "presión de la muestra") < 1e-7);
}

TEST(m3_ultra_celda_de_cilindros_concentricos) {
    const json::Value cj = json::parseFile(std::string(ORTMK_SOURCE_DIR) + "/../modelos/M3_ultra/celda.json");
    CellConfig cfg = CellConfig::fromJson(cj);
    cfg.dr_mm = cfg.dz_mm = 0.5;  // malla gruesa: la prueba va rápida
    CellScenario sc = CellScenario::fromJson(*cj.find("escenario"));
    sc.duration_s = 450;
    sc.dt_s = 0.5;
    const CellResult r = simulateCell(cfg, sc);
    // El serpentín deja la muestra cerca del exterior; el láser la lleva a la consigna sin saturarse.
    CHECK(r.T_sample_in_C > 18 && r.T_sample_in_C < 19);
    CHECK(std::fabs(r.T_contact.back() - 20.0) < 0.02);
    CHECK(r.laser_saturated_frac < 0.05 && r.laser_mean_W > 0);
    CHECK(r.peltier_saturated_frac < 0.05);
    CHECK(r.t_ready_s >= 0 && r.t_ready_s < 200);
    // Al calentarse con las válvulas cerradas sube la presión (membrana: decenas de hPa por kelvin).
    CHECK(r.P_mean_hPa > 1013.25);
    // El piezo ve el golpe de los 400 s.
    bool golpe = false;
    for (const auto& [t, w] : r.piezo_detections) golpe = golpe || (std::fabs(t - 400) < 1 && w.find("golpe") != std::string::npos);
    CHECK(golpe);
    // Sin Peltier que enfríe (desfase 0) el láser no puede bajar la muestra: la consigna por encima del
    // exterior es lo que lo hace posible.
    CHECK(liquidExpansion("agua") > 2e-4 && liquidExpansion("etanol:96") > 4 * liquidExpansion("agua"));
}

int main() {
    int failed = 0;
    for (const auto& t : registry()) {
        try {
            t.fn();
            std::cout << "  ok    " << t.name << "\n";
        } catch (const Failure& f) {
            ++failed;
            std::cout << "  FALLA " << t.name << "\n        " << f.msg << "\n";
        } catch (const std::exception& e) {
            ++failed;
            std::cout << "  FALLA " << t.name << "\n        excepción: " << e.what() << "\n";
        }
    }
    std::cout << (registry().size() - failed) << "/" << registry().size() << " pruebas correctas\n";
    return failed ? 1 : 0;
}
