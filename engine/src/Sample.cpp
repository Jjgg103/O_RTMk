#include "ortmk/Sample.hpp"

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
    throw std::runtime_error("muestra desconocida «" + spec + "» (aire, agua, sacarosa:<°Bx>, n:<nD>[:V[:dn/dT[:k]]])");
}

}  // namespace ortmk
