// O_RTMk — óptica de materiales: índice del aire, vidrios del prisma (Sellmeier + Schott térmico),
// agua (IAPWS R9-97), sacarosa (tabla ICUMSA) y reflexión de Fresnel.
//
// Convención: salvo que el nombre diga «Absolute», los índices son RELATIVOS AL AIRE
// (convención de refractometría y de los catálogos de vidrio). Longitudes de onda en µm,
// temperaturas en °C, ángulos en radianes.
#pragma once

#include <array>
#include <complex>
#include <numbers>
#include <string>
#include <vector>

namespace ortmk {

inline constexpr double kPi = std::numbers::pi;
inline constexpr double kDeg = kPi / 180.0;
inline constexpr double kSodiumD_um = 0.58929;   // línea D del sodio (589,3 nm)
inline constexpr double kReferenceT_C = 20.0;    // temperatura de referencia (nD20)

// ---- aire --------------------------------------------------------------------
// Índice absoluto del aire estándar (15 °C, 101 325 Pa, 0 % HR, 450 ppm CO2), Ciddor (1996).
double airIndex(double lambda_um);

// ---- vidrios -------------------------------------------------------------------
struct Sellmeier {
    std::array<double, 3> B{};
    std::array<double, 3> C{};  // µm²
    double operator()(double lambda_um) const;
};

// Coeficientes de la fórmula térmica de Schott (índice absoluto, T0 = 20 °C).
// En cero por defecto: copiarlos de la hoja de datos del fabricante.
struct SchottThermal {
    double D0 = 0, D1 = 0, D2 = 0, E0 = 0, E1 = 0, lambdaTK_um = 0;
    bool isZero() const { return D0 == 0 && D1 == 0 && D2 == 0 && E0 == 0 && E1 == 0; }
    // Δn(λ, ΔT) dado n(λ, 20 °C).
    double deltaN(double n20, double lambda_um, double T_C) const;
};

struct Glass {
    std::string name;
    Sellmeier sellmeier;
    double nd_catalog = 0;  // nd del catálogo (587,56 nm), para verificación
    double vd_catalog = 0;  // número de Abbe del catálogo
    SchottThermal thermal;

    double index(double lambda_um, double T_C = kReferenceT_C) const;
    double nd() const { return index(0.5875618); }
    double abbe() const;  // (nd − 1)/(nF − nC)
};

const std::vector<Glass>& glassCatalog();
const Glass& glassByName(const std::string& name);

// ---- agua ------------------------------------------------------------------------
// Densidad del agua pura sin aire disuelto a 101 325 Pa (Tanaka et al., 2001), kg/m³. 0–40 °C.
double waterDensity(double T_C);
// Índice ABSOLUTO del agua, formulación IAPWS R9-97 (Harvey et al., 1998).
// Válida en 0,2–1,1 µm, −12–500 °C, 0–1060 kg/m³. rho < 0 ⇒ densidad de Tanaka.
double waterIndexAbsolute(double lambda_um, double T_C, double rho_kg_m3 = -1);
// Índice del agua relativo al aire.
double waterIndex(double lambda_um, double T_C);

// ---- sacarosa ------------------------------------------------------------------
// Tabla ICUMSA (1974) de nD a 20 °C y 589,3 nm frente a °Brix (% en masa), 0–85 °Bx.
const std::vector<std::array<double, 2>>& sucroseTable();
double sucroseIndex20(double brix);                    // interpolación cúbica monótona
double brixFromIndex20(double n);                      // inversa (NaN fuera de 0–85 °Bx)
// Aproximación: la dispersión y el coeficiente térmico de la disolución son los del agua.
double sucroseIndex(double brix, double lambda_um, double T_C);

// ---- Fresnel ---------------------------------------------------------------------
struct Fresnel {
    double Rs = 0, Rp = 0;
    double R() const { return 0.5 * (Rs + Rp); }
};
// Reflectancia en la interfaz medio 1 (real, n1) → medio 2 (complejo, n2 = n + ik) con incidencia θ1.
// Incluye reflexión total interna y la reflexión total atenuada (n2 absorbente).
Fresnel fresnel(double n1, std::complex<double> n2, double theta1);
// Transmitancias de potencia (s, p) entre medios transparentes; 0 si hay reflexión total.
std::array<double, 2> fresnelTransmission(double n1, double n2, double theta1);

}  // namespace ortmk
