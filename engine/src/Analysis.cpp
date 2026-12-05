#include "ortmk/Analysis.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "ortmk/Numerics.hpp"

namespace ortmk {

namespace {
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

double median(std::vector<double> v) {
    if (v.empty()) return kNaN;
    const auto mid = v.begin() + static_cast<long>(v.size() / 2);
    std::nth_element(v.begin(), mid, v.end());
    return *mid;
}
}  // namespace

EdgeMethod parseEdgeMethod(const std::string& s) {
    if (s == "gradiente" || s == "gradient") return EdgeMethod::Gradient;
    if (s == "umbral" || s == "threshold") return EdgeMethod::Threshold;
    if (s == "modelo" || s == "model") return EdgeMethod::Model;
    throw std::runtime_error("método de borde desconocido «" + s + "» (gradiente, umbral, modelo)");
}

std::string edgeMethodName(EdgeMethod m) {
    switch (m) {
        case EdgeMethod::Gradient: return "gradiente";
        case EdgeMethod::Threshold: return "umbral";
        case EdgeMethod::Model: return "modelo";
    }
    return "?";
}

Atc parseAtc(const std::string& s) {
    if (s == "ninguna" || s == "none") return Atc::None;
    if (s == "agua" || s == "water" || s == "sacarosa") return Atc::Water;
    throw std::runtime_error("ATC desconocida «" + s + "» (ninguna, agua)");
}

std::string atcName(Atc a) { return a == Atc::None ? "ninguna" : "agua"; }

Ratio normalizeProfile(const Profile& sample, const Profile& reference, const Profile& dark, double minReference) {
    const std::size_t n = sample.adu.size();
    if (reference.adu.size() != n || (!dark.adu.empty() && dark.adu.size() != n))
        throw std::runtime_error("perfiles de distinta longitud");
    Ratio out;
    out.r.assign(n, 0.0);
    out.valid.assign(n, 0);
    std::vector<double> den(n);
    double mx = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const double d = dark.adu.empty() ? 0.0 : dark.adu[i];
        den[i] = reference.adu[i] - d;
        mx = std::max(mx, den[i]);
    }
    if (!(mx > 0)) throw std::runtime_error("la referencia no tiene señal");
    for (std::size_t i = 0; i < n; ++i) {
        const double d = dark.adu.empty() ? 0.0 : dark.adu[i];
        if (den[i] > minReference * mx) {
            out.r[i] = (sample.adu[i] - d) / den[i];
            out.valid[i] = 1;
        }
    }
    return out;
}

namespace {

// Rellena los píxeles no válidos con el valor válido más cercano y suaviza.
std::vector<double> smoothValid(const Ratio& ratio, double sigma) {
    const std::size_t n = ratio.r.size();
    std::vector<double> x(n, kNaN);
    double last = kNaN;
    for (std::size_t i = 0; i < n; ++i) {
        if (ratio.valid[i]) last = ratio.r[i];
        x[i] = last;
    }
    double next = kNaN;
    for (std::size_t i = n; i-- > 0;) {
        if (ratio.valid[i]) next = ratio.r[i];
        else if (!std::isfinite(x[i])) x[i] = next;
    }
    for (double& v : x)
        if (!std::isfinite(v)) v = 0;
    return gaussianBlur(x, sigma);
}

struct Located {
    bool ok = false;
    int i = 0;
    double sub = 0;
    std::vector<double> rs;
    std::string message;
};

Located locate(const Ratio& ratio, double smooth) {
    Located L;
    const int n = static_cast<int>(ratio.r.size());
    L.rs = smoothValid(ratio, smooth);
    const int guard = static_cast<int>(std::ceil(2 * smooth)) + 1;
    double best = 0;
    for (int i = 1; i + 1 < n; ++i) {
        bool ok = true;
        for (int k = -guard; k <= guard && ok; ++k) ok = (i + k >= 0 && i + k < n && ratio.valid[i + k]);
        if (!ok) continue;
        const double g = 0.5 * (L.rs[i + 1] - L.rs[i - 1]);
        if (g > best) {
            best = g;
            L.i = i;
        }
    }
    if (!(best > 1e-4)) {
        L.message = "no se encontró un borde claro/oscuro (¿fuera de rango o sin muestra?)";
        return L;
    }
    const int i = L.i;
    const double gm = 0.5 * (L.rs[i] - L.rs[i - 2 >= 0 ? i - 2 : 0]);
    const double g0 = best;
    const double gp = 0.5 * (L.rs[i + 2 < n ? i + 2 : n - 1] - L.rs[i]);
    const double den = gm - 2 * g0 + gp;
    L.sub = (std::fabs(den) > 1e-15) ? std::clamp(0.5 * (gm - gp) / den, -0.5, 0.5) : 0.0;
    L.ok = true;
    return L;
}

// Mesetas: medianas en [i − 3w, i − 1,5w] y [i + 1,5w, i + 3w].
void plateaus(const Ratio& ratio, const Located& L, int w, Edge& e) {
    const int n = static_cast<int>(ratio.r.size());
    w = std::max(w, 4);
    std::vector<double> lo, hi;
    for (int k = L.i - 3 * w; k <= L.i - 3 * w / 2; ++k)
        if (k >= 0 && k < n && ratio.valid[k]) lo.push_back(L.rs[k]);
    for (int k = L.i + 3 * w / 2; k <= L.i + 3 * w; ++k)
        if (k >= 0 && k < n && ratio.valid[k]) hi.push_back(L.rs[k]);
    e.low = lo.empty() ? L.rs[std::max(0, L.i - 1)] : median(lo);
    e.high = hi.empty() ? L.rs[std::min(n - 1, L.i + 1)] : median(hi);
    // Anchura 10–90 %.
    const double a = e.low + 0.1 * (e.high - e.low), b = e.low + 0.9 * (e.high - e.low);
    int i10 = L.i, i90 = L.i;
    while (i10 > 0 && L.rs[i10] > a) --i10;
    while (i90 < n - 1 && L.rs[i90] < b) ++i90;
    e.width_px = i90 - i10;
}

// Suavizado automático: σ = anchura 10–90 % del borde / 6 (medida con σ = 2).
// Devuelve también esa anchura, que fija las ventanas de las mesetas.
std::pair<double, int> autoSmooth(const Ratio& ratio, double smooth_px) {
    const Located L0 = locate(ratio, smooth_px > 0 ? smooth_px : 2.0);
    if (!L0.ok) return {smooth_px > 0 ? smooth_px : 2.0, 8};
    Edge e0;
    plateaus(ratio, L0, static_cast<int>(std::ceil(4 * (smooth_px > 0 ? smooth_px : 2.0))), e0);
    const int w = std::max(5, static_cast<int>(e0.width_px));
    if (smooth_px > 0) return {smooth_px, w};
    return {std::clamp(e0.width_px / 6.0, 1.0, 25.0), w};
}

}  // namespace

Edge findEdgeGradient(const Ratio& ratio, double smooth_px) {
    Edge e;
    const auto [sigma, w] = autoSmooth(ratio, smooth_px);
    const Located L = locate(ratio, sigma);
    if (!L.ok) {
        e.message = L.message;
        return e;
    }
    e.ok = true;
    e.pixel = L.i + L.sub;
    plateaus(ratio, L, w, e);
    return e;
}

Edge findEdgeThreshold(const Ratio& ratio, double smooth_px) {
    Edge e;
    const auto [sigma, w] = autoSmooth(ratio, smooth_px);
    const Located L = locate(ratio, sigma);
    if (!L.ok) {
        e.message = L.message;
        return e;
    }
    plateaus(ratio, L, w, e);
    const double level = 0.5 * (e.low + e.high);
    const int n = static_cast<int>(L.rs.size());
    int k = L.i;
    while (k > 0 && L.rs[k] > level) --k;
    while (k + 1 < n && L.rs[k + 1] <= level) ++k;
    if (k + 1 >= n) {
        e.message = "umbral fuera del sensor";
        return e;
    }
    const double y0 = L.rs[k], y1 = L.rs[k + 1];
    e.pixel = k + (y1 != y0 ? (level - y0) / (y1 - y0) : 0.5);
    e.ok = true;
    return e;
}

double atcTo20(double nT, double T_C, Atc atc, double lambda_um) {
    if (atc == Atc::None) return nT;
    return nT - (waterIndex(lambda_um, T_C) - waterIndex(lambda_um, kReferenceT_C));
}

json::Value Reading::toJson() const {
    json::Value v = json::Value::object();
    v["ok"] = ok;
    if (!message.empty()) v["mensaje"] = message;
    v["metodo"] = edgeMethodName(method);
    v["atc"] = atcName(atc);
    v["T_muestra_C"] = sample_T_C;
    v["T_prisma_C"] = prism_T_C;
    v["borde_px"] = edge_px;
    v["n_T"] = n_T;
    v["n_20"] = n_20;
    v["brix"] = std::isfinite(brix) ? json::Value(brix) : json::Value();
    v["theta_c_deg"] = theta_c_deg;
    v["dn_por_px"] = dn_dpx;
    v["contraste"] = contrast;
    v["anchura_borde_px"] = width_px;
    return v;
}

// ---- Refractometer ------------------------------------------------------------------
Refractometer::Refractometer(Instrument calibrated) : in_(std::move(calibrated)) {}

double Refractometer::indexAtPixel(double edge_px, double prism_T_C) const {
    return in_.pixelToIndex(edge_px, in_.lambda0_um(), prism_T_C);
}

double Refractometer::fitModel(const Ratio& ratio, double n_guess, const Conditions& c, const AnalysisOptions& o) const {
    if (!sim_) const_cast<Refractometer*>(this)->sim_ = std::make_shared<Simulator>(in_);
    const Simulator& sim = *sim_;
    const int N = in_.sensor.pixels;
    const double l0 = in_.lambda0_um();
    const double p_guess = in_.indexToPixel(n_guess, l0, c.prism_T_C);
    if (!std::isfinite(p_guess)) return kNaN;
    const int W = o.model_window_px > 0 ? o.model_window_px : std::clamp(N / 20, 20, 200);
    const int first = std::max(0, static_cast<int>(p_guess) - W);
    const int last = std::min(N, static_cast<int>(p_guess) + W + 1);
    const Conditions cm{kReferenceT_C, c.prism_T_C};
    const auto air = sim.irradiance(AirSample{}, cm, first, last);

    const auto sse = [&](double n) {
        const AbbeSample s(n, o.model_abbe, 0.0, 0.0);
        const auto m = sim.irradiance(s, cm, first, last);
        double smm = 0, srm = 0;
        std::vector<double> model(m.size(), 0.0);
        for (int i = first; i < last; ++i) {
            const auto k = static_cast<std::size_t>(i - first);
            if (!ratio.valid[i] || air[k] <= 1e-12) continue;
            model[k] = m[k] / air[k];
            smm += model[k] * model[k];
            srm += ratio.r[i] * model[k];
        }
        const double a = smm > 0 ? srm / smm : 1.0;
        double s2 = 0;
        for (int i = first; i < last; ++i) {
            const auto k = static_cast<std::size_t>(i - first);
            if (!ratio.valid[i] || air[k] <= 1e-12) continue;
            const double d = ratio.r[i] - a * model[k];
            s2 += d * d;
        }
        return s2;
    };
    const double dn = std::fabs(in_.indexPerPixel(n_guess, l0, c.prism_T_C));
    const double half = std::max(0.5 * W * dn, 2e-4);
    const auto br = brentMinimize(sse, n_guess - half, n_guess + half, 1e-11);
    return br.x;
}

Reading Refractometer::analyze(const Profile& sample, const Profile& reference, const Profile& dark, const Conditions& c,
                               const AnalysisOptions& o) const {
    Reading rd;
    rd.method = o.method;
    rd.atc = o.atc;
    rd.sample_T_C = c.sample_T_C;
    rd.prism_T_C = c.prism_T_C;
    const Ratio ratio = normalizeProfile(sample, reference, dark, o.min_reference);
    const Edge e = (o.method == EdgeMethod::Threshold) ? findEdgeThreshold(ratio, o.smooth_px) : findEdgeGradient(ratio, o.smooth_px);
    if (!e.ok) {
        rd.message = e.message;
        rd.brix = kNaN;
        return rd;
    }
    rd.edge_px = e.pixel;
    rd.contrast = e.high - e.low;
    rd.width_px = e.width_px;
    rd.n_T = indexAtPixel(e.pixel, c.prism_T_C);
    if (o.method == EdgeMethod::Model) {
        rd.n_T = fitModel(ratio, rd.n_T, c, o);
        rd.edge_px = in_.indexToPixel(rd.n_T, in_.lambda0_um(), c.prism_T_C);
    }
    if (!std::isfinite(rd.n_T)) {
        rd.message = "el borde cae fuera del rango del modelo";
        rd.brix = kNaN;
        return rd;
    }
    const double l0 = in_.lambda0_um();
    rd.n_20 = atcTo20(rd.n_T, c.sample_T_C, o.atc, l0);
    rd.brix = brixFromIndex20(rd.n_20);
    rd.theta_c_deg = std::asin(rd.n_T / in_.prismIndex(l0, c.prism_T_C)) / kDeg;
    rd.dn_dpx = in_.indexPerPixel(rd.n_T, l0, c.prism_T_C);
    rd.ok = true;
    return rd;
}

// ---- calibración ------------------------------------------------------------------------
json::Value CalibrationResult::toJson() const {
    json::Value v = json::Value::object();
    v["metodo"] = edgeMethodName(method);
    v["parametros_ajustados"] = json::Value::array(parameters);
    v["error_antes"] = json::Value::array(before_n);
    v["error_despues"] = json::Value::array(after_n);
    v["rms_despues"] = rms_after;
    v["iteraciones"] = iterations;
    json::Value& p = v["valores"];
    p["pixel_eje"] = instrument.sensor.p0();
    p["focal_mm"] = instrument.lens.focal_mm;
    p["beta_deg"] = instrument.prism.beta_deg;
    v["instrumento"] = instrument.toJson();
    return v;
}

CalibrationResult calibrate(const Instrument& nominal, const std::vector<Standard>& standards, const AnalysisOptions& o,
                            std::vector<std::string> parameters) {
    if (standards.empty()) throw std::runtime_error("calibración: se necesita al menos un patrón");
    CalibrationResult res;
    res.method = o.method;
    const double l0 = nominal.lambda0_um();

    std::vector<Ratio> ratios;
    std::vector<double> edges, known;
    for (const auto& s : standards) {
        ratios.push_back(normalizeProfile(s.profile, s.reference, s.dark, o.min_reference));
        const Edge e = (o.method == EdgeMethod::Threshold) ? findEdgeThreshold(ratios.back(), o.smooth_px)
                                                           : findEdgeGradient(ratios.back(), o.smooth_px);
        if (!e.ok) throw std::runtime_error("calibración: patrón «" + s.sample->describe() + "»: " + e.message);
        edges.push_back(e.pixel);
        known.push_back(s.sample->index(l0, s.conditions.sample_T_C).real());
    }

    const std::size_t m = standards.size();
    if (parameters.empty()) {
        parameters = {"pixel_eje"};
        if (m >= 2) parameters.push_back("focal_mm");
        if (m >= 4) parameters.push_back("beta_deg");
    }
    if (parameters.size() > m) throw std::runtime_error("calibración: más parámetros que patrones");
    res.parameters = parameters;

    const auto apply = [&](const std::vector<double>& x) {
        Instrument in = nominal;
        for (std::size_t k = 0; k < parameters.size(); ++k) {
            if (parameters[k] == "pixel_eje") in.sensor.center_px = x[k];
            else if (parameters[k] == "focal_mm") in.lens.focal_mm = x[k];
            else if (parameters[k] == "beta_deg") in.prism.beta_deg = x[k];
        }
        return in;
    };
    const auto errors = [&](const Instrument& in) {
        std::vector<double> r(m);
        const Refractometer rf(in);
        for (std::size_t i = 0; i < m; ++i) {
            const auto& c = standards[i].conditions;
            double n = rf.indexAtPixel(edges[i], c.prism_T_C);
            if (o.method == EdgeMethod::Model) n = rf.fitModel(ratios[i], n, c, o);
            r[i] = std::isfinite(n) ? n - known[i] : 1.0;
        }
        return r;
    };

    std::vector<double> x0, steps;
    for (const auto& p : parameters) {
        if (p == "pixel_eje") {
            x0.push_back(nominal.sensor.p0());
            steps.push_back(0.05);
        } else if (p == "focal_mm") {
            x0.push_back(nominal.lens.focal_mm);
            steps.push_back(nominal.lens.focal_mm * 1e-4);
        } else if (p == "beta_deg") {
            x0.push_back(nominal.prism.beta_deg);
            steps.push_back(1e-4);
        } else {
            throw std::runtime_error("calibración: parámetro desconocido «" + p + "» (pixel_eje, focal_mm, beta_deg)");
        }
    }

    res.before_n = errors(nominal);
    const auto lm = levenbergMarquardt([&](const std::vector<double>& x) { return errors(apply(x)); }, x0, steps, 60);
    res.iterations = lm.iterations;
    res.instrument = apply(lm.x);
    res.after_n = errors(res.instrument);
    double s = 0;
    for (double v : res.after_n) s += v * v;
    res.rms_after = std::sqrt(s / static_cast<double>(m));
    return res;
}

}  // namespace ortmk
