#include "ortmk/Optics.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ortmk {

// ---- aire ------------------------------------------------------------------------
double airIndex(double lambda_um) {
    // Ciddor (1996), ec. (1): aire estándar con 450 ppm de CO2. σ en µm⁻¹.
    const double s2 = 1.0 / (lambda_um * lambda_um);
    return 1.0 + 1e-8 * (5792105.0 / (238.0185 - s2) + 167917.0 / (57.362 - s2));
}

// ---- vidrios -----------------------------------------------------------------------
double Sellmeier::operator()(double lambda_um) const {
    const double l2 = lambda_um * lambda_um;
    double n2 = 1.0;
    for (int k = 0; k < 3; ++k) n2 += B[k] * l2 / (l2 - C[k]);
    return std::sqrt(n2);
}

double SchottThermal::deltaN(double n20, double lambda_um, double T_C) const {
    if (isZero()) return 0.0;
    const double dT = T_C - kReferenceT_C;
    const double l2 = lambda_um * lambda_um;
    const double tk2 = lambdaTK_um * lambdaTK_um;
    return (n20 * n20 - 1.0) / (2.0 * n20) *
           (D0 * dT + D1 * dT * dT + D2 * dT * dT * dT + (E0 * dT + E1 * dT * dT) / (l2 - tk2));
}

double Glass::index(double lambda_um, double T_C) const {
    const double n20 = sellmeier(lambda_um);
    return n20 + thermal.deltaN(n20, lambda_um, T_C);
}

double Glass::abbe() const {
    const double nF = index(0.4861327), nC = index(0.6562725);
    return (nd() - 1.0) / (nF - nC);
}

const std::vector<Glass>& glassCatalog() {
    // Coeficientes de Sellmeier del catálogo óptico de Schott (relativos al aire, 20 °C).
    // Coeficientes térmicos (Δn absoluto, fórmula de Schott): N-BK7 y N-SF11; en los demás quedan en cero.
    static const std::vector<Glass> catalog = {
        {"N-BK7",
         {{1.03961212, 0.231792344, 1.01046945}, {0.00600069867, 0.0200179144, 103.560653}},
         1.51680, 64.17,
         // Coeficientes térmicos de la hoja de datos de Schott (N-BK7).
         {1.86e-6, 1.31e-8, -1.37e-11, 4.34e-7, 6.27e-10, 0.17}},
        {"N-SF10",
         {{1.62153902, 0.256287842, 1.64447552}, {0.0122241457, 0.0595736775, 147.468793}},
         1.72828, 28.53, {}},
        {"N-SF11",
         {{1.73759695, 0.313747346, 1.89878101}, {0.013188707, 0.0623068142, 155.23629}},
         1.78472, 25.68,
         // Hoja de datos de Schott del N-SF11 (01-02-2014): dn_abs/dT ≈ 0,8·10⁻⁶/K en la línea e a 20–40 °C.
         {-3.56e-6, 9.20e-9, -2.10e-11, 9.65e-7, 1.44e-9, 0.294}},
        {"N-SF57",
         {{1.87543831, 0.37375749, 2.30001797}, {0.0141749518, 0.0640509927, 177.389795}},
         1.84666, 23.78, {}},
        {"N-LASF9",
         {{2.00029547, 0.298926886, 1.80691843}, {0.0121426017, 0.0538736236, 156.530829}},
         1.85025, 32.17, {}},
    };
    return catalog;
}

const Glass& glassByName(const std::string& name) {
    for (const auto& g : glassCatalog())
        if (g.name == name) return g;
    std::string known;
    for (const auto& g : glassCatalog()) known += (known.empty() ? "" : ", ") + g.name;
    throw std::runtime_error("vidrio desconocido «" + name + "» (disponibles: " + known + ")");
}

// ---- agua --------------------------------------------------------------------------
double waterDensity(double T_C) {
    // Tanaka, Girard, Davis, Peuto y Bignell, Metrologia 38 (2001) 301, ec. (1).
    constexpr double a1 = -3.983035, a2 = 301.797, a3 = 522528.9, a4 = 69.34881, a5 = 999.974950;
    const double t = T_C;
    return a5 * (1.0 - (t + a1) * (t + a1) * (t + a2) / (a3 * (t + a4)));
}

double waterIndexAbsolute(double lambda_um, double T_C, double rho) {
    // IAPWS R9-97: Release on the Refractive Index of Ordinary Water Substance as a Function
    // of Wavelength, Temperature and Pressure (Harvey, Gallagher y Levelt Sengers, 1998).
    if (rho < 0) rho = waterDensity(T_C);
    constexpr double a0 = 0.244257733, a1 = 9.74634476e-3, a2 = -3.73234996e-3, a3 = 2.68678472e-4,
                     a4 = 1.58920570e-3, a5 = 2.45934259e-3, a6 = 0.900704920, a7 = -1.66626219e-2;
    constexpr double lUV = 0.2292020, lIR = 5.432937;
    const double Tb = (T_C + 273.15) / 273.15;
    const double rb = rho / 1000.0;
    const double lb = lambda_um / 0.589;
    const double l2 = lb * lb;
    const double rhs = a0 + a1 * rb + a2 * Tb + a3 * l2 * Tb + a4 / l2 + a5 / (l2 - lUV * lUV) +
                       a6 / (l2 - lIR * lIR) + a7 * rb * rb;
    const double A = rb * rhs;  // (n² − 1)/(n² + 2)
    return std::sqrt((1.0 + 2.0 * A) / (1.0 - A));
}

double waterIndex(double lambda_um, double T_C) {
    return waterIndexAbsolute(lambda_um, T_C) / airIndex(lambda_um);
}

// ---- sacarosa --------------------------------------------------------------------
const std::vector<std::array<double, 2>>& sucroseTable() {
    // ICUMSA (1974), nD a 20 °C frente a % de sacarosa en masa (cada 5 %).
    // Verificar contra la norma ICUMSA SPS-3 antes de un uso metrológico.
    static const std::vector<std::array<double, 2>> t = {
        {0, 1.33299},  {5, 1.34026},  {10, 1.34783}, {15, 1.35567}, {20, 1.36384}, {25, 1.37233},
        {30, 1.38115}, {35, 1.39032}, {40, 1.39986}, {45, 1.40978}, {50, 1.42009}, {55, 1.43080},
        {60, 1.44193}, {65, 1.45348}, {70, 1.46546}, {75, 1.47787}, {80, 1.49071}, {85, 1.50398},
    };
    return t;
}

namespace {
// Interpolación cúbica de Hermite con pendientes de Fritsch–Carlson (monótona).
double pchip(const std::vector<std::array<double, 2>>& t, double x) {
    const std::size_t n = t.size();
    if (x <= t.front()[0]) {
        const double s = (t[1][1] - t[0][1]) / (t[1][0] - t[0][0]);
        return t[0][1] + s * (x - t[0][0]);
    }
    if (x >= t.back()[0]) {
        const double s = (t[n - 1][1] - t[n - 2][1]) / (t[n - 1][0] - t[n - 2][0]);
        return t[n - 1][1] + s * (x - t[n - 1][0]);
    }
    std::vector<double> d(n - 1), m(n);
    for (std::size_t k = 0; k + 1 < n; ++k) d[k] = (t[k + 1][1] - t[k][1]) / (t[k + 1][0] - t[k][0]);
    m[0] = d[0];
    m[n - 1] = d[n - 2];
    for (std::size_t k = 1; k + 1 < n; ++k) m[k] = (d[k - 1] * d[k] <= 0) ? 0.0 : 2.0 / (1.0 / d[k - 1] + 1.0 / d[k]);
    std::size_t k = 0;
    while (x > t[k + 1][0]) ++k;
    const double h = t[k + 1][0] - t[k][0];
    const double s = (x - t[k][0]) / h;
    const double h00 = (1 + 2 * s) * (1 - s) * (1 - s), h10 = s * (1 - s) * (1 - s);
    const double h01 = s * s * (3 - 2 * s), h11 = s * s * (s - 1);
    return h00 * t[k][1] + h10 * h * m[k] + h01 * t[k + 1][1] + h11 * h * m[k + 1];
}
}  // namespace

double sucroseIndex20(double brix) { return pchip(sucroseTable(), brix); }

double brixFromIndex20(double n) {
    const auto& t = sucroseTable();
    if (!(n >= t.front()[1] - 1e-9 && n <= t.back()[1] + 1e-9)) return std::numeric_limits<double>::quiet_NaN();
    double lo = 0, hi = t.back()[0];
    for (int it = 0; it < 80; ++it) {
        const double mid = 0.5 * (lo + hi);
        (sucroseIndex20(mid) < n ? lo : hi) = mid;
    }
    return std::clamp(0.5 * (lo + hi), 0.0, t.back()[0]);
}

double sucroseIndex(double brix, double lambda_um, double T_C) {
    return sucroseIndex20(brix) + (waterIndex(lambda_um, T_C) - waterIndex(kSodiumD_um, kReferenceT_C));
}

// ---- Fresnel ---------------------------------------------------------------------
Fresnel fresnel(double n1, std::complex<double> n2, double theta1) {
    using C = std::complex<double>;
    const double s = n1 * std::sin(theta1);
    const double c1 = std::cos(theta1);
    // q = n2 cos θ2 = √(n2² − n1² sin² θ1), rama con Im(q) ≥ 0 (onda transmitida que decae).
    C q = std::sqrt(n2 * n2 - C(s * s, 0.0));
    if (q.imag() < 0 || (q.imag() == 0 && q.real() < 0)) q = -q;
    const C rs = (n1 * c1 - q) / (n1 * c1 + q);
    const C rp = (n2 * n2 * c1 - n1 * q) / (n2 * n2 * c1 + n1 * q);
    return {std::norm(rs), std::norm(rp)};
}

std::array<double, 2> fresnelTransmission(double n1, double n2, double theta1) {
    const double s2 = n1 / n2 * std::sin(theta1);
    if (std::fabs(s2) >= 1.0) return {0.0, 0.0};
    const Fresnel f = fresnel(n1, std::complex<double>(n2, 0.0), theta1);
    return {1.0 - f.Rs, 1.0 - f.Rp};
}

}  // namespace ortmk
