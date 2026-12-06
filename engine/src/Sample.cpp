#include "ortmk/Sample.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "ortmk/Optics.hpp"

namespace ortmk {

namespace {
std::string fmt(const char* f, double a, double b = 0, double c = 0, double d = 0) {
    char buf[160];
    std::snprintf(buf, sizeof buf, f, a, b, c, d);
    return buf;
}
}  // namespace

double Sample::nD(double T_C) const { return index(kSodiumD_um, T_C).real(); }

std::complex<double> AirSample::index(double, double) const { return {1.0, 0.0}; }

std::complex<double> WaterSample::index(double lambda_um, double T_C) const {
    return {waterIndex(lambda_um, T_C), 0.0};
}

SucroseSample::SucroseSample(double brix, double k) : brix_(brix), k_(k) {
    if (brix < 0 || brix > 85) throw std::runtime_error("sacarosa: °Bx fuera de 0–85");
}
std::complex<double> SucroseSample::index(double lambda_um, double T_C) const {
    return {sucroseIndex(brix_, lambda_um, T_C), k_};
}
std::string SucroseSample::describe() const { return fmt("sacarosa %.3g °Bx (ICUMSA)", brix_); }
std::string SucroseSample::spec() const {
    return k_ > 0 ? fmt("sacarosa:%.10g:%.6g", brix_, k_) : fmt("sacarosa:%.10g", brix_);
}

AbbeSample::AbbeSample(double nD20, double abbeV, double dndT, double k)
    : nD_(nD20), V_(abbeV), dndT_(dndT), k_(k) {
    if (nD20 < 1.0 || abbeV <= 0) throw std::runtime_error("muestra: nD o V no válidos");
    // Cauchy n = A + B/λ² ajustada a nD y nF − nC = (nD − 1)/V.
    constexpr double lF = 0.4861327, lC = 0.6562725;
    B_ = (nD20 - 1.0) / abbeV / (1.0 / (lF * lF) - 1.0 / (lC * lC));
    A_ = nD20 - B_ / (kSodiumD_um * kSodiumD_um);
}
std::complex<double> AbbeSample::index(double lambda_um, double T_C) const {
    return {A_ + B_ / (lambda_um * lambda_um) + dndT_ * (T_C - kReferenceT_C), k_};
}
std::string AbbeSample::describe() const { return fmt("líquido nD20 = %.6f, V = %.3g, dn/dT = %.3g /K", nD_, V_, dndT_); }
std::string AbbeSample::spec() const {
    std::string s = fmt("n:%.10g:%.6g:%.6g", nD_, V_, dndT_);
    if (k_ > 0) s += fmt(":%.6g", k_);
    return s;
}

// ---- catálogo de muestras tabuladas -----------------------------------------------------------------
// nD20 frente a la concentración en masa. Fuentes: CRC Handbook of Chemistry and Physics, «Concentrative
// properties of aqueous solutions» (glucosa, NaCl, etanol, glicerina); Glycerine Producers' Association
// (glicerina); tabla de Chataway / AOAC 969.38 (miel); Quan y Fry (agua de mar). Valores leídos de tablas
// publicadas con 4 decimales: incertidumbre de tabla de unos ±0,0002–0,0005 en n.
const std::vector<SampleCatalogEntry>& sampleCatalog() {
    static const std::vector<SampleCatalogEntry> cat = [] {
        std::vector<SampleCatalogEntry> v;
        auto add = [&](SampleCatalogEntry e) { v.push_back(std::move(e)); };
        add({"glucosa", "disolución de glucosa", "glucosa", "% en masa", "CRC Handbook", 0, 40, 10,
             {{0, 1.3330}, {2, 1.3359}, {4, 1.3388}, {6, 1.3417}, {8, 1.3447}, {10, 1.3477}, {14, 1.3538}, {20, 1.3635},
              {24, 1.3700}, {30, 1.3801}, {40, 1.3986}},
             0.01, 0, 1.53, 50, -2.0e-4, 1e300, "agua"});
        add({"sal", "salmuera (NaCl)", "NaCl", "% en masa", "CRC Handbook", 0, 26, 10,
             {{0, 1.3330}, {1, 1.3347}, {2, 1.3365}, {4, 1.3400}, {6, 1.3435}, {8, 1.3470}, {10, 1.3505}, {12, 1.3541},
              {14, 1.3576}, {16, 1.3612}, {18, 1.3648}, {20, 1.3684}, {22, 1.3721}, {24, 1.3757}, {26, 1.3795}},
             0.01, 0, 1.544, 42.7, -0.4e-4, 1e300, "agua"});
        add({"agua_mar", "agua de mar", "salinidad", "‰", "Quan y Fry (1995), aproximación lineal", 0, 45, 35,
             {{0, 1.3330}, {10, 1.33475}, {20, 1.3365}, {30, 1.33825}, {35, 1.33913}, {40, 1.3400}, {45, 1.34088}},
             0.001, 0, 1.544, 42.7, -0.4e-4, 1e300, "agua"});
        add({"etanol", "mezcla de etanol y agua", "etanol", "% en masa", "CRC Handbook", 0, 100, 12,
             {{0, 1.3330}, {5, 1.3360}, {10, 1.3395}, {15, 1.3432}, {20, 1.3469}, {25, 1.3505}, {30, 1.3535}, {35, 1.3562},
              {40, 1.3583}, {50, 1.3612}, {60, 1.3630}, {70, 1.3638}, {80, 1.3638}, {90, 1.3627}, {100, 1.3614}},
             0.01, 0, 1.3614, 59, -4.0e-4, 70, "etanol"});
        add({"glicerina", "mezcla de glicerina y agua", "glicerina", "% en masa", "CRC Handbook / Glycerine Producers' Association", 0, 100, 50,
             {{0, 1.3330}, {10, 1.3448}, {20, 1.3575}, {30, 1.3707}, {40, 1.3841}, {50, 1.3981}, {60, 1.4129}, {70, 1.4278},
              {80, 1.4429}, {90, 1.4580}, {100, 1.4740}},
             0.01, 0, 1.4740, 58, -2.7e-4, 1e300, "glicerina"});
        add({"miel", "miel", "humedad", "% de agua", "Chataway / AOAC 969.38", 13, 25, 18,
             {{13, 1.5044}, {14, 1.5018}, {15, 1.4992}, {16, 1.4966}, {17, 1.4940}, {18, 1.4915}, {19, 1.4890}, {20, 1.4865},
              {21, 1.4840}, {22, 1.4815}, {23, 1.4790}, {24, 1.4765}, {25, 1.4740}},
             -0.01, 1.0, 1.55, 50, -2.6e-4, 1e300, "miel"});
        add({"aceite_oliva", "aceite de oliva virgen", "", "", "Codex Stan 33 (nD40 1,4677–1,4705) llevado a 20 °C", 0, 0, 0,
             {{0, 1.4690}, {1, 1.4690}}, 0, 1.0, 1.4690, 57, -3.6e-4, 1e300, "aceite"});
        add({"aceite_girasol", "aceite de girasol", "", "", "Codex Stan 210 (nD40 1,461–1,468) llevado a 20 °C", 0, 0, 0,
             {{0, 1.4718}, {1, 1.4718}}, 0, 1.0, 1.4718, 50, -3.6e-4, 1e300, "aceite"});
        return v;
    }();
    return cat;
}

namespace {
double interp(const std::vector<std::array<double, 2>>& t, double c) {
    if (c <= t.front()[0]) return t.front()[1];
    for (std::size_t i = 1; i < t.size(); ++i)
        if (c <= t[i][0]) {
            const double f = (c - t[i - 1][0]) / (t[i][0] - t[i - 1][0]);
            return t[i - 1][1] + f * (t[i][1] - t[i - 1][1]);
        }
    return t.back()[1];
}
}  // namespace

TabulatedSample::TabulatedSample(const SampleCatalogEntry& e, double c, double k) : e_(e), c_(c), k_(k) {
    if (e.c_max > e.c_min && (c < e.c_min - 1e-9 || c > e.c_max + 1e-9))
        throw std::runtime_error(e.key + ": " + e.quantity + " fuera de " + fmt("%g–%g ", e.c_min, e.c_max) + e.unit);
    w_ = std::clamp(e.w_offset + e.w_per_c * c, 0.0, 1.0);
    constexpr double lF = 0.4861327, lC = 0.6562725;
    Bs_ = (e.solute_n - 1.0) / e.solute_V / (1.0 / (lF * lF) - 1.0 / (lC * lC));
}
std::complex<double> TabulatedSample::index(double lambda_um, double T_C) const {
    const double n20 = interp(e_.table, c_);
    const double water = waterIndex(lambda_um, T_C) - waterIndex(kSodiumD_um, kReferenceT_C);
    const double solute = Bs_ * (1.0 / (lambda_um * lambda_um) - 1.0 / (kSodiumD_um * kSodiumD_um)) + e_.solute_dndT * (T_C - kReferenceT_C);
    return {n20 + (1.0 - w_) * water + w_ * solute, k_};
}
std::string TabulatedSample::describe() const {
    if (e_.quantity.empty()) return e_.name + " (" + e_.source + ")";
    return e_.name + ", " + fmt("%g ", c_) + e_.unit + " (" + e_.source + ")";
}
std::string TabulatedSample::spec() const {
    std::string s = e_.quantity.empty() ? e_.key : e_.key + fmt(":%.10g", c_);
    if (k_ > 0) s += fmt(":%.6g", k_);
    return s;
}
bool TabulatedSample::quantityFromIndex20(double n, double& value) const {
    if (e_.quantity.empty()) return false;
    const auto& t = e_.table;
    for (std::size_t i = 1; i < t.size(); ++i) {
        if (t[i - 1][0] >= e_.invert_max) break;
        const double a = t[i - 1][1], b = t[i][1];
        if ((n - a) * (n - b) <= 0 && a != b) {
            value = t[i - 1][0] + (n - a) / (b - a) * (t[i][0] - t[i - 1][0]);
            return true;
        }
    }
    return false;
}

bool SucroseSample::quantityFromIndex20(double n, double& value) const {
    value = brixFromIndex20(n);
    return std::isfinite(value);
}

SamplePtr makeSample(const std::string& spec) {
    std::vector<std::string> p;
    std::stringstream ss(spec);
    for (std::string tok; std::getline(ss, tok, ':');) p.push_back(tok);
    if (p.empty()) throw std::runtime_error("muestra vacía");
    const auto num = [&](std::size_t i, double def) {
        if (i >= p.size() || p[i].empty()) return def;
        try {
            return std::stod(p[i]);
        } catch (...) {
            throw std::runtime_error("muestra «" + spec + "»: número no válido «" + p[i] + "»");
        }
    };
    const std::string& kind = p[0];
    if (kind == "aire" || kind == "air") return std::make_shared<AirSample>();
    if (kind == "agua" || kind == "water") return std::make_shared<WaterSample>();
    if (kind == "sacarosa" || kind == "brix") return std::make_shared<SucroseSample>(num(1, 0), num(2, 0));
    if (kind == "n") {
        if (p.size() < 2) throw std::runtime_error("muestra «n:» requiere nD");
        return std::make_shared<AbbeSample>(num(1, 1.4), num(2, 55.0), num(3, -2.0e-4), num(4, 0.0));
    }
    for (const auto& e : sampleCatalog())
        if (kind == e.key) return std::make_shared<TabulatedSample>(e, e.quantity.empty() ? 0.0 : num(1, e.c_default), num(e.quantity.empty() ? 1 : 2, 0.0));
    std::string known = "aire, agua, sacarosa:<°Bx>, n:<nD>[:V[:dn/dT[:k]]]";
    for (const auto& e : sampleCatalog()) known += ", " + e.key + (e.quantity.empty() ? "" : ":<" + e.unit + ">");
    throw std::runtime_error("muestra desconocida «" + spec + "» (" + known + ")");
}

}  // namespace ortmk
