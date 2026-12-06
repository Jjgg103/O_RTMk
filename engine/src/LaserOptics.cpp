#include "ortmk/LaserOptics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <random>
#include <stdexcept>

#include "ortmk/Analysis.hpp"
#include "ortmk/Optics.hpp"
#include "ortmk/Simulator.hpp"

namespace ortmk {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

Vec2 unit(Vec2 v) { return v * (1.0 / std::sqrt(v.dot(v))); }

bool refract(Vec2 d, Vec2 N, double n1, double n2, Vec2& out) {
    const double eta = n1 / n2;
    const double ci = -N.dot(d);
    const double k = 1.0 - eta * eta * (1.0 - ci * ci);
    if (k < 0) return false;
    out = unit(d * eta + N * (eta * ci - std::sqrt(k)));
    return true;
}

json::Value pt(Vec2 v) {
    json::Value a = json::Value::array();
    a.push(v.x);
    a.push(v.y);
    return a;
}

struct Side {
    Vec2 a, b, normal;  // normal exterior unitaria
};

std::vector<Side> edgesOf(const Polygon& poly) {
    std::vector<Side> e;
    const double sign = polygonArea(poly) > 0 ? 1.0 : -1.0;  // antihorario ⇒ normal = (e.y, −e.x)
    for (std::size_t i = 0; i < poly.size(); ++i) {
        const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
        const Vec2 t = b - a;
        if (t.dot(t) < 1e-18) continue;
        e.push_back({a, b, unit(Vec2{t.y, -t.x}) * sign});
    }
    return e;
}

// Intersección del rayo p + t·d con el segmento [a, b] (t > eps).
double hit(Vec2 p, Vec2 d, Vec2 a, Vec2 b) {
    const Vec2 e = b - a;
    const double den = d.cross(e);
    if (std::fabs(den) < 1e-15) return kInf;
    const Vec2 ap = a - p;
    const double t = ap.cross(e) / den, s = ap.cross(d) / den;
    return (t > 1e-7 && s >= -1e-9 && s <= 1 + 1e-9) ? t : kInf;
}

double rodIndex(const std::string& material, double lambda_um) {
    try {
        return glassByName(material).index(lambda_um);
    } catch (const std::exception&) {
        return 1.5;
    }
}

}  // namespace

LaserRefractometer::LaserRefractometer(Design d) : d_(std::move(d)) {
    prism_ = &d_.require("prisma");
    (void)d_.require("muestra");
    (void)glassByName(prism_->material);
}

double LaserRefractometer::prismIndex(double lambda_nm, double T_prism) const {
    return glassByName(prism_->material).index(lambda_nm * 1e-3, T_prism);
}

std::vector<LaserRay> LaserRefractometer::trace(const Sample* sample, double T_sample, double lambda_nm, double T_prism,
                                                int n_rays) const {
    const double lum = lambda_nm * 1e-3;
    const double np = prismIndex(lambda_nm, T_prism);
    const std::complex<double> ns = sample ? sample->index(lum, T_sample) : std::complex<double>(0, 0);
    const double nrod = rodIndex(d_.rod.material, lum);
    const double pol = d_.laser.polarization_deg * kDeg;
    const double fp = std::cos(pol) * std::cos(pol), fs = 1.0 - fp;

    const auto& prismPoly = prism_->polygons.front();
    const auto edges = edgesOf(prismPoly);
    const DesignPart& samplePart = d_.require("muestra");

    // Medio exterior en un punto del contorno del prisma.
    const auto outside = [&](Vec2 q, Vec2 n) -> const DesignPart* {
        const Vec2 probe = q + n * 0.02;
        for (const auto& p : d_.parts) {
            if (&p == prism_) continue;
            if (p.contains(probe)) return &p;
            for (const auto& poly : p.polygons)
                if (distanceToBoundary(poly, q) < 0.02) return &p;
        }
        return nullptr;
    };

    std::vector<LaserRay> rays;
    rays.reserve(n_rays);
    const Vec2 dL = d_.laser.direction;
    const Vec2 uL{-dL.y, dL.x};
    const double w = 0.5 * d_.laser.beam_diameter_mm;  // radio 1/e²
    for (int k = 0; k < n_rays; ++k) {
        LaserRay r;
        const double t = (n_rays == 1) ? 0.0 : -1.5 * w + 3.0 * w * k / (n_rays - 1);
        r.weight = std::exp(-2.0 * t * t / (w * w));
        double Ps = fs, Pp = fp;
        Vec2 p = d_.laser.origin + uL * t;
        Vec2 d = dL;
        r.path.push_back(p);

        // Varilla de vidrio (cilindro de eje y): abre el haz en abanico en el plano xz.
        if (d_.rod.present) {
            const Vec2 pc = p - d_.rod.center;
            const double b = d.dot(pc), c = pc.dot(pc) - d_.rod.radius_mm * d_.rod.radius_mm;
            const double disc = b * b - c;
            if (disc > 0) {
                const double t1 = -b - std::sqrt(disc);
                if (t1 > 0) {
                    const Vec2 q1 = p + d * t1;
                    const Vec2 n1 = unit(q1 - d_.rod.center);
                    Vec2 din;
                    const double i1 = std::acos(std::clamp(-n1.dot(d), -1.0, 1.0));
                    const Fresnel f1 = fresnel(1.0, nrod, i1);
                    refract(d, n1, 1.0, nrod, din);
                    Ps *= 1 - f1.Rs;
                    Pp *= 1 - f1.Rp;
                    const Vec2 qc = q1 - d_.rod.center;
                    const double b2 = din.dot(qc), c2 = qc.dot(qc) - d_.rod.radius_mm * d_.rod.radius_mm;
                    const double t2 = -b2 + std::sqrt(std::max(b2 * b2 - c2, 0.0));
                    const Vec2 q2 = q1 + din * t2;
                    const Vec2 n2 = unit(q2 - d_.rod.center);
                    Vec2 dout;
                    if (!refract(din, n2 * -1.0, nrod, 1.0, dout)) {
                        r.path.push_back(q1);
                        r.path.push_back(q2);
                        r.status = "varilla";
                        rays.push_back(std::move(r));
                        continue;
                    }
                    const double i2 = std::acos(std::clamp(din.dot(n2), -1.0, 1.0));
                    const Fresnel f2 = fresnel(nrod, 1.0, i2);
                    Ps *= 1 - f2.Rs;
                    Pp *= 1 - f2.Rp;
                    r.path.push_back(q1);
                    r.path.push_back(q2);
                    p = q2;
                    d = dout;
                }
            }
        }

        // Entrada en el prisma.
        double tb = kInf;
        const Side* eb = nullptr;
        for (const auto& e : edges) {
            const double th = hit(p, d, e.a, e.b);
            if (th < tb && e.normal.dot(d) < 0) {
                tb = th;
                eb = &e;
            }
        }
        if (!eb) {
            r.path.push_back(p + d * 60.0);
            r.status = "sin_prisma";
            rays.push_back(std::move(r));
            continue;
        }
        p = p + d * tb;
        r.path.push_back(p);
        {
            const double i = std::acos(std::clamp(-eb->normal.dot(d), -1.0, 1.0));
            const Fresnel f = fresnel(1.0, np, i);
            Ps *= 1 - f.Rs;
            Pp *= 1 - f.Rp;
            Vec2 dn;
            refract(d, eb->normal, 1.0, np, dn);
            d = dn;
        }

        // Dentro del prisma: hasta 10 interacciones.
        bool sampleHit = false, dryHit = false, done = false;
        for (int it = 0; it < 10 && !done; ++it) {
            double tm = kInf;
            const Side* em = nullptr;
            for (const auto& e : edges) {
                const double th = hit(p, d, e.a, e.b);
                if (th < tm && e.normal.dot(d) > 0) {
                    tm = th;
                    em = &e;
                }
            }
            if (!em) {
                r.status = "perdido";
                break;
            }
            p = p + d * tm;
            r.path.push_back(p);
            const double ci = std::clamp(d.dot(em->normal), -1.0, 1.0);
            const double inc = std::acos(ci);
            const Vec2 refl = d - em->normal * (2.0 * d.dot(em->normal));
            const DesignPart* out = outside(p, em->normal);
            if (out == &samplePart) {
                if (!sample) {  // trazado geométrico: espejo ideal
                    if (!sampleHit) {
                        r.theta = inc;
                        r.hit_x = p.x;
                    }
                } else {
                    const Fresnel f = fresnel(np, ns, inc);
                    if (!sampleHit) {
                        r.theta = inc;
                        r.hit_x = p.x;
                    }
                    r.into_sample += r.weight * (Ps * (1 - f.Rs) + Pp * (1 - f.Rp));
                    Ps *= f.Rs;
                    Pp *= f.Rp;
                }
                sampleHit = true;
                d = refl;
                continue;
            }
            if (out) {
                r.status = "contacto_" + out->role;
                done = true;
                break;
            }
            // Aire.
            if (np * std::sin(inc) >= 1.0) {
                if (!sampleHit) dryHit = true;
                d = refl;
                continue;
            }
            const Fresnel f = fresnel(np, 1.0, inc);
            Ps *= 1 - f.Rs;
            Pp *= 1 - f.Rp;
            Vec2 dn;
            refract(d, em->normal * -1.0, np, 1.0, dn);
            d = dn;
            // Hacia la pantalla.
            const Vec2 so = d_.screen.origin, se = so + d_.screen.direction * d_.screen.length_mm;
            const double ts = hit(p, d, so, se);
            if (std::isfinite(ts)) {
                const Vec2 q = p + d * ts;
                r.path.push_back(q);
                r.s = (q - so).dot(d_.screen.direction);
                r.status = (sampleHit && !dryHit) ? "pantalla" : "cara_seca";
            } else {
                r.path.push_back(p + d * 80.0);
                r.status = "fuera_pantalla";
            }
            done = true;
        }
        if (r.status.empty()) r.status = "perdido";
        r.power = Ps + Pp;
        if (!sampleHit) r.theta = kNaN;
        rays.push_back(std::move(r));
    }
    return rays;
}

const LaserRefractometer::Map& LaserRefractometer::mapping(double lambda_nm, double T_prism) const {
    for (const auto& m : cache_)
        if (m.lambda_nm == lambda_nm && m.T == T_prism) return m;
    const auto rays = trace(nullptr, 20.0, lambda_nm, T_prism, 6001);
    struct P {
        double th, s, w;
    };
    std::vector<P> pts;
    for (const auto& r : rays)
        if (r.status == "pantalla" && std::isfinite(r.theta)) pts.push_back({r.theta, r.s, r.weight});
    if (pts.size() < 10) throw std::runtime_error("óptica: el abanico no llega a la muestra y a la pantalla (revise el CAD)");
    std::sort(pts.begin(), pts.end(), [](const P& a, const P& b) { return a.th < b.th; });
    // Promedio ponderado en intervalos de θ (los rayos de un mismo θ difieren por el ancho del haz).
    Map m;
    m.lambda_nm = lambda_nm;
    m.T = T_prism;
    const double t0 = pts.front().th, t1 = pts.back().th;
    const int bins = std::clamp(static_cast<int>(pts.size() / 8), 10, 600);
    std::vector<double> sw(bins, 0), ss(bins, 0), st(bins, 0), s2(bins, 0);
    for (const auto& q : pts) {
        const int b = std::min(bins - 1, static_cast<int>((q.th - t0) / (t1 - t0) * bins));
        sw[b] += q.w;
        ss[b] += q.w * q.s;
        st[b] += q.w * q.th;
        s2[b] += q.w * q.s * q.s;
    }
    for (int b = 0; b < bins; ++b)
        if (sw[b] > 0) {
            m.theta.push_back(st[b] / sw[b]);
            m.s.push_back(ss[b] / sw[b]);
            const double mean = ss[b] / sw[b];
            // Varianza de s dentro del intervalo, descontando la que produce la propia pendiente s(θ).
            m.sigma.push_back(std::sqrt(std::max(0.0, s2[b] / sw[b] - mean * mean)));
        }
    // Debe ser monótona en s: se descartan los intervalos que rompen la monotonía.
    const bool inc = m.s.back() > m.s.front();
    std::vector<double> th2, sm2, sg2;
    for (std::size_t i = 0; i < m.s.size(); ++i)
        if (sm2.empty() || (inc ? m.s[i] > sm2.back() : m.s[i] < sm2.back())) {
            th2.push_back(m.theta[i]);
            sm2.push_back(m.s[i]);
            sg2.push_back(m.sigma[i]);
        }
    // La pendiente dentro de un intervalo también ensancha: se resta (σ_pend = |ds/dθ|·Δθ/√12).
    for (std::size_t i = 0; i < sm2.size(); ++i) {
        const std::size_t a = i > 0 ? i - 1 : i, b = i + 1 < sm2.size() ? i + 1 : i;
        if (a == b) continue;
        const double slope = (sm2[b] - sm2[a]) / (th2[b] - th2[a]);
        const double sp = std::fabs(slope) * (t1 - t0) / bins / std::sqrt(12.0);
        sg2[i] = std::sqrt(std::max(0.0, sg2[i] * sg2[i] - sp * sp));
    }
    m.theta = th2;
    m.s = sm2;
    m.sigma = sg2;
    cache_.push_back(m);
    return cache_.back();
}

namespace {
double interp(const std::vector<double>& x, const std::vector<double>& y, double v) {
    const bool inc = x.back() > x.front();
    if (inc ? (v < x.front() || v > x.back()) : (v > x.front() || v < x.back())) return kNaN;
    std::size_t k = 0;
    while (k + 2 < x.size() && (inc ? x[k + 1] < v : x[k + 1] > v)) ++k;
    const double t = (v - x[k]) / (x[k + 1] - x[k]);
    return y[k] + t * (y[k + 1] - y[k]);
}
}  // namespace

double LaserRefractometer::screenForIndex(double n, double lambda_nm, double T_prism) const {
    const double np = prismIndex(lambda_nm, T_prism);
    if (!(n > 0 && n < np)) return kNaN;
    const Map& m = mapping(lambda_nm, T_prism);
    return interp(m.theta, m.s, std::asin(n / np));
}

double LaserRefractometer::screenBlur(double theta, double lambda_nm, double T_prism) const {
    const Map& m = mapping(lambda_nm, T_prism);
    return interp(m.theta, m.sigma, theta);
}

double LaserRefractometer::indexForScreen(double s, double lambda_nm, double T_prism) const {
    const Map& m = mapping(lambda_nm, T_prism);
    const double th = interp(m.s, m.theta, s);
    return prismIndex(lambda_nm, T_prism) * std::sin(th);
}

LaserResult LaserRefractometer::simulate(const Sample& s, double T_sample, double T_prism, int n_rays, int n_draw) const {
    LaserResult res;
    const double lnm = d_.laser.wavelength_nm;
    res.lambda_nm = lnm;
    res.n_prism = prismIndex(lnm, T_prism);
    res.n_sample = s.index(lnm * 1e-3, T_sample).real();
    res.theta_c_deg = std::asin(std::min(1.0, res.n_sample / res.n_prism)) / kDeg;
    const Map& m = mapping(lnm, T_prism);
    res.theta_min_deg = m.theta.front() / kDeg;
    res.theta_max_deg = m.theta.back() / kDeg;
    res.n_min = res.n_prism * std::sin(m.theta.front());
    res.n_max = res.n_prism * std::sin(m.theta.back());
    res.edge_s = screenForIndex(res.n_sample, lnm, T_prism);
    res.edge_blur_mm = kNaN;
    if (std::isfinite(res.edge_s)) {
        // Geométrico (rayos de igual θ) + divergencia del láser (σ ≈ L·div/4 con L hasta la pantalla).
        const double geo = screenBlur(std::asin(res.n_sample / res.n_prism), lnm, T_prism);
        const Vec2 q = d_.screen.origin + d_.screen.direction * res.edge_s;
        Vec2 c{0, 0};  // centroide (de vértices) del prisma
        for (const auto& v : prism_->polygons.front()) c = c + v;
        c = c * (1.0 / static_cast<double>(prism_->polygons.front().size()));
        const double L = std::sqrt((q - c).dot(q - c));
        const double div = L * d_.laser.divergence_mrad * 1e-3 / 4.0;
        res.edge_div_mm = div;
        res.edge_blur_mm = std::sqrt(geo * geo + div * div);
    }
    if (std::isfinite(res.edge_s)) {
        const double a = indexForScreen(res.edge_s - 0.5, lnm, T_prism), b = indexForScreen(res.edge_s + 0.5, lnm, T_prism);
        res.dn_ds = (std::isfinite(a) && std::isfinite(b)) ? b - a : kNaN;
    } else {
        res.dn_ds = kNaN;
    }

    const auto rays = trace(&s, T_sample, lnm, T_prism, n_rays);
    double wsum = 0, into = 0;
    res.hit_x_min = kInf;
    res.hit_x_max = -kInf;
    // Con detector, el perfil se calcula a medio píxel; con regla basta con 0,25 mm.
    const double bin = d_.detector.present ? 0.5 * d_.detector.pitch_mm() : 0.25;
    const int nb = std::max(1, static_cast<int>(std::ceil(d_.screen.length_mm / bin)));
    std::vector<std::pair<double, double>> hits;  // (s, potencia)
    for (const auto& r : rays) {
        wsum += r.weight;
        into += r.into_sample;
        if (std::isfinite(r.theta)) {
            res.hit_x_min = std::min(res.hit_x_min, r.hit_x);
            res.hit_x_max = std::max(res.hit_x_max, r.hit_x);
        }
        if (r.status == "pantalla" || r.status == "cara_seca") hits.emplace_back(r.s, r.weight * r.power);
    }
    res.power_into_sample = wsum > 0 ? into / wsum : 0;
    // Perfil: cada rayo deposita su potencia con un núcleo gaussiano cuya anchura sigue al espaciado típico
    // entre rayos en la pantalla (evita el aliasing de un histograma con un número finito de rayos).
    std::sort(hits.begin(), hits.end());
    std::vector<double> gaps;
    for (std::size_t i = 1; i < hits.size(); ++i)
        if (hits[i].first - hits[i - 1].first > 1e-9) gaps.push_back(hits[i].first - hits[i - 1].first);
    double spacing = bin;
    if (!gaps.empty()) {
        std::nth_element(gaps.begin(), gaps.begin() + gaps.size() / 2, gaps.end());
        spacing = gaps[gaps.size() / 2];
    }
    const double sigma = std::max(1.2 * bin, 2.0 * spacing);
    std::vector<double> Is(nb, 0.0);
    for (const auto& [sh, w] : hits) {
        const int b0 = std::max(0, static_cast<int>((sh - 3 * sigma) / bin));
        const int b1 = std::min(nb - 1, static_cast<int>((sh + 3 * sigma) / bin));
        for (int b = b0; b <= b1; ++b) {
            const double u = ((b + 0.5) * bin - sh) / sigma;
            Is[b] += w * std::exp(-0.5 * u * u);
        }
    }
    double mx = 0;
    for (double v : Is) mx = std::max(mx, v);
    res.profile_peak = wsum > 0 ? mx / wsum : 0.0;
    for (int b = 0; b < nb; ++b) {
        res.profile.s.push_back((b + 0.5) * bin);
        res.profile.intensity.push_back(mx > 0 ? Is[b] / mx : 0.0);
    }
    // Anchura 10–90 % del borde, relativa a la intensidad a cada lado (en ±8 mm).
    res.edge_width_mm = kNaN;
    if (std::isfinite(res.edge_s)) {
        const auto valueAt = [&](double s0) {
            const int b = std::clamp(static_cast<int>(s0 / bin), 0, nb - 1);
            return res.profile.intensity[b];
        };
        const bool inc = m.s.back() > m.s.front();
        const double dir = inc ? 1.0 : -1.0;  // lado claro (θ > θc)
        const double hi = valueAt(res.edge_s + dir * 6.0), lo = valueAt(res.edge_s - dir * 6.0);
        if (hi > lo) {
            const double a = lo + 0.1 * (hi - lo), b = lo + 0.9 * (hi - lo);
            double s10 = res.edge_s, s90 = res.edge_s;
            for (double x = res.edge_s; std::fabs(x - res.edge_s) < 8; x -= dir * bin)
                if (valueAt(x) <= a) {
                    s10 = x;
                    break;
                }
            for (double x = res.edge_s; std::fabs(x - res.edge_s) < 8; x += dir * bin)
                if (valueAt(x) >= b) {
                    s90 = x;
                    break;
                }
            res.edge_width_mm = std::max(bin, std::fabs(s90 - s10));
        }
    }
    // Rayos para dibujar: uniformes en el haz.
    if (n_draw > 0)
        for (int k = 0; k < n_draw; ++k) res.rays.push_back(rays[static_cast<std::size_t>(k) * (rays.size() - 1) / std::max(1, n_draw - 1)]);
    if (!std::isfinite(res.hit_x_min)) res.hit_x_min = res.hit_x_max = 0;
    return res;
}

json::Value LaserResult::toJson() const {
    json::Value v = json::Value::object();
    v["longitud_onda_nm"] = lambda_nm;
    v["n_prisma"] = n_prism;
    v["n_muestra"] = n_sample;
    v["theta_c_deg"] = theta_c_deg;
    v["borde_mm"] = edge_s;
    v["anchura_borde_mm"] = edge_width_mm;
    v["desenfoque_borde_mm"] = edge_blur_mm;
    v["dn_por_mm"] = dn_ds;
    v["theta_min_deg"] = theta_min_deg;
    v["theta_max_deg"] = theta_max_deg;
    v["n_min"] = n_min;
    v["n_max"] = n_max;
    v["fraccion_potencia_en_muestra"] = power_into_sample;
    v["zona_iluminada_mm"] = json::Value::array(std::vector<double>{hit_x_min, hit_x_max});
    json::Value rs = json::Value::array();
    for (const auto& r : rays) {
        json::Value rj = json::Value::object();
        json::Value path = json::Value::array();
        for (const auto& q : r.path) path.push(pt(q));
        rj["puntos"] = path;
        rj["estado"] = r.status;
        rj["theta_deg"] = std::isfinite(r.theta) ? json::Value(r.theta / kDeg) : json::Value();
        rj["potencia"] = r.power * r.weight;
        rs.push(rj);
    }
    v["rayos"] = rs;
    json::Value& p = v["pantalla"];
    p["s_mm"] = json::Value::array(profile.s);
    p["intensidad"] = json::Value::array(profile.intensity);
    return v;
}

// ---- detector de línea -------------------------------------------------------------------------
json::Value DetectorResult::toJson(bool profiles) const {
    json::Value v = json::Value::object();
    v["ok"] = ok;
    if (!message.empty()) v["mensaje"] = message;
    v["borde_verdadero_px"] = edge_true_px;
    v["borde_sin_ruido_px"] = edge_ideal_px;
    v["borde_medio_px"] = edge_mean_px;
    v["sigma_borde_px"] = edge_std_px;
    v["ensayos"] = trials;
    v["fallos"] = failures;
    v["dn_dpx"] = dn_dpx;
    v["senal_e"] = signal_e;
    v["snr_lectura"] = snr;
    v["anchura_borde_px"] = width_px;
    if (!method.empty()) {
        v["tipo"] = "instrumento";
        v["metodo"] = method;
        v["lecturas"] = frames;
        v["n_verdadero"] = n_true;
        v["n_medio"] = n_mean;
        v["sigma_n"] = n_std;
        v["error_n"] = n_mean - n_true;
        if (std::isfinite(brix_mean)) {
            v["brix_medio"] = brix_mean;
            v["sigma_brix"] = brix_std;
        }
        v["rango_n"] = json::Value::array(std::vector<double>{range_n_min, range_n_max});
    }
    if (profiles) {
        v["cociente_ideal"] = json::Value::array(ratio_ideal);
        v["cociente_ruido"] = json::Value::array(ratio_noisy);
    }
    return v;
}

DetectorResult simulateDetector(const LaserRefractometer& lr, const Sample& s, double T_sample, double T_prism, int trials, unsigned seed) {
    const Design& d = lr.design();
    if (!d.detector.present) throw std::runtime_error("detector: el diseño no tiene detector");
    const DetectorSpec& q = d.detector;
    DetectorResult R;
    const int N = q.pixels;
    const double pitch = q.pitch_mm();
    const double lnm = d.laser.wavelength_nm;
    const int nRays = 60001;
    const LaserResult rs = lr.simulate(s, T_sample, T_prism, nRays, 0);
    const LaserResult ra = lr.simulate(AirSample{}, T_sample, T_prism, nRays, 0);
    if (!std::isfinite(rs.edge_s)) {
        R.message = "la muestra queda fuera del sensor";
        return R;
    }
    const double ns = rs.n_sample;
    const bool inc = lr.screenForIndex(ns + 1e-3, lnm, T_prism) > lr.screenForIndex(ns - 1e-3, lnm, T_prism);
    R.edge_true_px = rs.edge_s / pitch - 0.5;
    {
        const double a = lr.indexForScreen(rs.edge_s - 5 * pitch, lnm, T_prism), b = lr.indexForScreen(rs.edge_s + 5 * pitch, lnm, T_prism);
        R.dn_dpx = (b - a) / 10.0;
    }
    // Perfiles por píxel (media de los dos medios píxeles), absolutos.
    const auto perPixel = [&](const LaserResult& r) {
        std::vector<double> e(N, 0.0);
        const auto& I = r.profile.intensity;
        for (int k = 0; k < N; ++k) {
            double acc = 0;
            int cnt = 0;
            for (int b = 2 * k; b <= 2 * k + 1; ++b)
                if (b < static_cast<int>(I.size())) {
                    acc += I[b];
                    ++cnt;
                }
            e[k] = cnt ? acc / cnt * r.profile_peak : 0.0;
        }
        return e;
    };
    std::vector<double> es = perPixel(rs), ea = perPixel(ra);
    const double sigmaPx = std::sqrt(q.blur_px * q.blur_px + std::pow(rs.edge_div_mm / pitch, 2));
    es = gaussianBlur(es, sigmaPx);
    ea = gaussianBlur(ea, sigmaPx);
    double peak = 0;
    for (double v : ea) peak = std::max(peak, v);
    if (!(peak > 0)) {
        R.message = "la referencia no llega al sensor";
        return R;
    }
    const double scale = q.peak_fraction * q.full_well_e / peak;
    for (double& v : es) v *= scale;
    for (double& v : ea) v *= scale;

    const double maxAdu = std::pow(2.0, q.adc_bits) - 1.0;
    const double gain = q.full_well_e / maxAdu;
    std::mt19937_64 rng(seed);
    std::normal_distribution<double> gauss(0.0, 1.0);
    const int frames = std::max(1, q.frames);
    // Lectura promediada (ADU) de un perfil de electrones medio; «mottle» genera el moteado de cada lectura.
    std::vector<double> mot;
    const auto acquire = [&](const std::vector<double>& e, bool noise, const std::function<void(std::vector<double>&)>& mottle) {
        std::vector<double> out(N, 0.0);
        for (int f = 0; f < (noise ? frames : 1); ++f) {
            if (mottle) mottle(mot);
            for (int k = 0; k < N; ++k) {
                double x = (mottle ? e[k] * mot[k] : e[k]) + q.dark_e;
                if (noise) x += std::sqrt(std::max(x, 0.0)) * gauss(rng) + q.read_noise_e * gauss(rng);
                x = std::min(x, q.full_well_e);
                const double adu = noise ? std::round(x / gain) : x / gain;
                out[k] += std::clamp(adu, 0.0, maxAdu);
            }
        }
        for (double& v : out) v /= (noise ? frames : 1);
        return out;
    };
    const auto speckle = [&]() {
        std::vector<double> g(N);
        for (double& v : g) v = gauss(rng);
        g = gaussianBlur(g, std::max(0.5, 0.5 * q.speckle_grain_px));
        double m2 = 0;
        for (double v : g) m2 += v * v;
        const double norm = std::sqrt(m2 / N);
        for (double& v : g) v = 1.0 + q.speckle_contrast * (norm > 0 ? v / norm : 0.0);
        return g;
    };
    const auto locateEdge = [&](const std::vector<double>& sample, const std::vector<double>& ref, const std::vector<double>& dark,
                                std::vector<double>* ratioOut, double* width) -> double {
        Profile ps{sample}, pr{ref}, pd{dark};
        if (!inc) {
            std::reverse(ps.adu.begin(), ps.adu.end());
            std::reverse(pr.adu.begin(), pr.adu.end());
            std::reverse(pd.adu.begin(), pd.adu.end());
        }
        const Ratio ratio = normalizeProfile(ps, pr, pd, 0.05);
        // Dos pasadas: una gruesa (σ grande) sitúa el borde sin que un grano de moteado lo confunda; la fina
        // busca el quiebre de Fresnel (pendiente infinita en θc) con poco suavizado en una ventana alrededor.
        const Edge coarse = findEdgeGradient(ratio, std::max(15.0, 3.0 * q.speckle_grain_px));
        Edge e = coarse;
        if (coarse.ok) {
            Ratio win = ratio;
            const int W = 80;
            for (int k = 0; k < N; ++k)
                if (std::fabs(k - coarse.pixel) > W) win.valid[k] = 0;
            e = findEdgeGradient(win, std::max(1.5, 0.5 * q.speckle_grain_px));
        }
        if (ratioOut) {
            *ratioOut = ratio.r;
            if (!inc) std::reverse(ratioOut->begin(), ratioOut->end());
        }
        if (width) *width = e.width_px;
        if (!e.ok) return kNaN;
        return inc ? e.pixel : (N - 1) - e.pixel;
    };
    const std::vector<double> zero(N, 0.0);
    {
        const auto S = acquire(es, false, {}), A = acquire(ea, false, {}), D = acquire(zero, false, {});
        R.edge_ideal_px = locateEdge(S, A, D, &R.ratio_ideal, &R.width_px);
    }
    // Señal en la meseta clara de la muestra (a 3 anchuras del borde).
    {
        const int off = static_cast<int>(std::max(20.0, 3 * R.width_px));
        const int k = std::clamp(static_cast<int>(R.edge_true_px) + (inc ? off : -off), 0, N - 1);
        R.signal_e = es[k];
        const double noise = std::sqrt(es[k] + q.dark_e + q.read_noise_e * q.read_noise_e + gain * gain / 12.0);
        R.snr = noise > 0 ? es[k] / noise : 0.0;
    }
    std::vector<double> edges;
    for (int t = 0; t < trials; ++t) {
        // Moteado: fijo durante la medida, o nuevo en cada lectura si la varilla vibra.
        std::function<void(std::vector<double>&)> mottle;
        if (q.speckle_contrast > 0) {
            if (q.speckle_varies) {
                mottle = [&](std::vector<double>& g) { g = speckle(); };
            } else {
                const auto fixedPattern = speckle();
                mottle = [fixedPattern](std::vector<double>& g) { g = fixedPattern; };
            }
        }
        const auto S = acquire(es, true, mottle), A = acquire(ea, true, {}), D = acquire(zero, true, {});
        const double p = locateEdge(S, A, D, t == 0 ? &R.ratio_noisy : nullptr, nullptr);
        if (std::isfinite(p) && std::fabs(p - R.edge_ideal_px) < 0.25 * N) edges.push_back(p);
        else ++R.failures;
    }
    R.trials = trials;
    if (edges.size() < 2) {
        R.message = "el borde no se encuentra con ruido";
        return R;
    }
    double m = 0;
    for (double v : edges) m += v;
    m /= edges.size();
    double v2 = 0;
    for (double v : edges) v2 += (v - m) * (v - m);
    R.edge_mean_px = m;
    R.edge_std_px = std::sqrt(v2 / (edges.size() - 1));
    R.ok = std::isfinite(R.edge_ideal_px);
    return R;
}

// ---- regla ------------------------------------------------------------------------------------
json::Value RulerResult::toJson() const {
    json::Value v = json::Value::object();
    v["desfase_mm"] = offset_mm;
    v["escala"] = scale;
    v["n_lambda_T"] = n_lambda_T;
    v["nD_T"] = nD_T;
    v["nD20"] = nD20;
    v["brix"] = std::isfinite(brix) ? json::Value(brix) : json::Value();
    return v;
}

RulerResult interpretRuler(const LaserRefractometer& lr, const RulerReading& sample, const RulerCalibration& cal) {
    RulerResult r;
    const double lnm = lr.design().laser.wavelength_nm;
    const double lum = lnm * 1e-3;
    double s = sample.s_mm;
    if (cal.has_water) {
        const double sw = lr.screenForIndex(waterIndex(lum, cal.water.T_C), lnm, cal.water.T_C);
        if (!std::isfinite(sw)) throw std::runtime_error("regla: el agua queda fuera de la pantalla");
        if (cal.has_second) {
            const SamplePtr p2 = makeSample(cal.second_spec);
            const double s2 = lr.screenForIndex(p2->index(lum, cal.second.T_C).real(), lnm, cal.second.T_C);
            if (!std::isfinite(s2)) throw std::runtime_error("regla: el segundo patrón queda fuera de la pantalla");
            r.scale = (s2 - sw) / (cal.second.s_mm - cal.water.s_mm);
            r.offset_mm = sw - r.scale * cal.water.s_mm;
            s = r.offset_mm + r.scale * sample.s_mm;
        } else {
            r.offset_mm = sw - cal.water.s_mm;
            s = sample.s_mm + r.offset_mm;
        }
    }
    const double T = sample.T_C;
    r.n_lambda_T = lr.indexForScreen(s, lnm, T);
    r.nD_T = r.n_lambda_T + (waterIndex(kSodiumD_um, T) - waterIndex(lum, T));
    r.nD20 = r.nD_T - (waterIndex(kSodiumD_um, T) - waterIndex(kSodiumD_um, kReferenceT_C));
    r.brix = brixFromIndex20(r.nD20);
    return r;
}

// ---- incertidumbre ---------------------------------------------------------------------------
json::Value UncertaintyBudget::toJson() const {
    json::Value v = json::Value::object();
    v["n"] = n;
    v["brix"] = std::isfinite(brix) ? json::Value(brix) : json::Value();
    json::Value it = json::Value::array();
    for (const auto& i : items) {
        json::Value e = json::Value::object();
        e["fuente"] = i.name;
        e["u_n"] = i.u_n;
        e["nota"] = i.note;
        it.push(e);
    }
    v["contribuciones"] = it;
    v["u_n"] = u_n;
    v["U_n_k2"] = U_n;
    v["u_brix"] = u_brix;
    v["U_brix_k2"] = U_brix;
    return v;
}

UncertaintyBudget uncertaintyBudget(const LaserRefractometer& lr, const Sample& s, double T, double gradient_C) {
    const Design& d = lr.design();
    const double lnm = d.laser.wavelength_nm, lum = lnm * 1e-3;
    UncertaintyBudget b;
    const LaserResult sim = lr.simulate(s, T, T, 4001, 0);
    if (!std::isfinite(sim.edge_s)) throw std::runtime_error("incertidumbre: la muestra queda fuera del rango del instrumento");
    const double dnds = std::fabs(sim.dn_ds);
    b.n = s.index(kSodiumD_um, kReferenceT_C).real();
    b.brix = brixFromIndex20(b.n);
    const double sq12 = std::sqrt(12.0), sq3 = std::sqrt(3.0);
    const double res = d.screen.resolution_mm;
    const auto add = [&](const std::string& n, double u, const std::string& note) { b.items.push_back({n, std::fabs(u), note}); };

    const auto num = [](double x, int dec) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.*f", dec, x);
        return std::string(buf);
    };
    if (d.detector.present) {
        // Sensor de línea: Monte Carlo de la muestra y del cero con agua.
        const DetectorResult ds = simulateDetector(lr, s, T, T, 200, 12345);
        const WaterSample water;
        const DetectorResult dw = simulateDetector(lr, water, T, T, 200, 54321);
        if (!ds.ok || !dw.ok) throw std::runtime_error("incertidumbre: el detector no encuentra el borde (" + ds.message + dw.message + ")");
        const double dnp = std::fabs(ds.dn_dpx);
        add("ruido del detector y moteado (muestra)", dnp * ds.edge_std_px,
            "σ = " + num(ds.edge_std_px, 2) + " px, " + std::to_string(d.detector.frames) + " lecturas promediadas");
        add("ruido del detector y moteado (cero con agua)", std::fabs(dw.dn_dpx) * dw.edge_std_px, "σ = " + num(dw.edge_std_px, 2) + " px");
        // El método localiza el máximo del gradiente, que no coincide con el ángulo crítico; el cero con agua
        // corrige la parte común y queda la diferencia entre muestra y agua.
        const double biasS = ds.edge_ideal_px - ds.edge_true_px, biasW = dw.edge_ideal_px - dw.edge_true_px;
        add("sesgo del método de borde (muestra − agua)", dnp * (biasS - biasW) / sq3,
            "sesgos " + num(biasS, 2) + " y " + num(biasW, 2) + " px, rectangular");
        add("paso de píxel (cuantización de la posición)", dnp * 0.02, "interpolación sub-píxel: ±0,02 px");
    } else {
        add("lectura de la regla (muestra)", dnds * res / sq12, "división de " + std::to_string(res).substr(0, 4) + " mm, rectangular");
        add("lectura de la regla (cero con agua)", dnds * res / sq12, "misma regla");
        const double blur = std::isfinite(sim.edge_blur_mm) ? sim.edge_blur_mm : 0.5;
        add("nitidez del borde (geometría + divergencia)", dnds * blur, "σ del quiebre en la pantalla");
        add("juicio visual del quiebre", dnds * d.screen.judgement_mm / sq3, "±" + std::to_string(d.screen.judgement_mm).substr(0, 4) + " mm, rectangular");
    }

    const double dT = 0.05;
    const double dnw = (waterIndex(kSodiumD_um, T + dT) - waterIndex(kSodiumD_um, T - dT)) / (2 * dT);
    const double dns = (s.index(kSodiumD_um, T + dT).real() - s.index(kSodiumD_um, T - dT).real()) / (2 * dT);
    const double ua = d.thermometer.present ? d.thermometer.accuracy_C : 1.0;
    add("exactitud del termómetro (ATC)", dnw * ua / sq3, "±" + std::to_string(ua).substr(0, 4) + " °C, rectangular");
    add("gradiente termómetro–cara de medida", dns * gradient_C / sq3, "del modelo térmico");
    {
        // Si el modelo de la muestra usa el mismo dn/dT que el agua (sacarosa ICUMSA aquí), la diferencia no se ve:
        // se toma a priori un ±10 % del coeficiente del agua.
        const double diff = std::fabs(dns - dnw);
        const bool prior = diff < 1e-3 * std::fabs(dnw);
        add("ATC: coeficiente térmico de la muestra ≠ agua",
            (prior ? 0.10 * std::fabs(dnw) : diff) * std::fabs(T - kReferenceT_C) / sq3,
            prior ? "modelo con dn/dT del agua: ±10 % a priori" : "diferencia de dn/dT del modelo");
    }

    // Longitud de onda real distinta de la nominal (el agua del cero también se mide con ella).
    {
        const double tol = d.laser.wavelength_tolerance_nm;
        const double l2 = lnm + tol;
        const double sw = lr.screenForIndex(waterIndex(l2 * 1e-3, T), l2, T);
        const double ss = lr.screenForIndex(s.index(l2 * 1e-3, T).real(), l2, T);
        RulerCalibration cal;
        cal.has_water = true;
        cal.water = {sw, T};
        const RulerResult rr = interpretRuler(lr, {ss, T}, cal);
        RulerCalibration cal0;
        cal0.has_water = true;
        cal0.water = {lr.screenForIndex(waterIndex(lum, T), lnm, T), T};
        const RulerResult r0 = interpretRuler(lr, {sim.edge_s, T}, cal0);
        add("longitud de onda del láser", (rr.nD20 - r0.nD20) / sq3, "±" + std::to_string(tol).substr(0, 4) + " nm");
        const double sys = r0.nD20 - b.n;
        const double dispW = std::fabs(waterIndex(kSodiumD_um, T) - waterIndex(lum, T));
        if (std::fabs(sys) < 1e-9)
            add("dispersión de la muestra (λ láser → 589 nm con la del agua)", d.dispersion_prior * dispW / sq3,
                "modelo con la dispersión del agua: ±" + num(100 * d.dispersion_prior, 0) + " % a priori");
        else
            add("dispersión de la muestra (λ láser → 589 nm con la del agua)", sys / sq3, "sistemático del modelo");
    }
    // Temperatura del prisma distinta de la de la muestra (3 °C sin control; con la placa controlada,
    // la del diseño).
    {
        const double dTp = d.control.present ? d.control.prism_offset_C : 3.0;
        const double Tp = T + dTp;
        const double sw = lr.screenForIndex(waterIndex(lum, T), lnm, Tp);
        const double ss = lr.screenForIndex(s.index(lum, T).real(), lnm, Tp);
        RulerCalibration cal;
        cal.has_water = true;
        cal.water = {sw, T};
        const RulerResult rr = interpretRuler(lr, {ss, T}, cal);
        RulerCalibration cal0;
        cal0.has_water = true;
        cal0.water = {lr.screenForIndex(waterIndex(lum, T), lnm, T), T};
        const RulerResult r0 = interpretRuler(lr, {sim.edge_s, T}, cal0);
        add("temperatura del prisma (±" + num(dTp, 1) + " °C)", (rr.nD20 - r0.nD20) / sq3, "dn/dT del vidrio");
    }
    double s2 = 0;
    for (const auto& i : b.items) s2 += i.u_n * i.u_n;
    b.u_n = std::sqrt(s2);
    b.U_n = 2 * b.u_n;
    const double dB = 0.5;
    const double nb = std::isfinite(b.brix) ? b.brix : 0.0;
    const double dndB = (sucroseIndex20(nb + dB) - sucroseIndex20(std::max(0.0, nb - dB))) / (nb + dB - std::max(0.0, nb - dB));
    b.u_brix = b.u_n / dndB;
    b.U_brix = 2 * b.u_brix;
    return b;
}

}  // namespace ortmk
