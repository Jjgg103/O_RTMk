// O_RTMk — modelos de muestra: índice complejo n(λ, T) + i·k relativo al aire.
#pragma once

#include <complex>
#include <memory>
#include <array>
#include <string>
#include <vector>

#include "ortmk/Json.hpp"

namespace ortmk {

class Sample {
public:
    virtual ~Sample() = default;
    virtual std::complex<double> index(double lambda_um, double T_C) const = 0;
    virtual std::string describe() const = 0;
    virtual std::string spec() const = 0;  // texto que reconstruye la muestra con makeSample()
    double nD(double T_C = 20.0) const;    // parte real a 589,3 nm
    // Magnitud propia de la muestra (concentración, salinidad, humedad…) a partir de nD20. Devuelve false si
    // la muestra no tiene una o si nD20 cae fuera de su tabla (o donde la tabla no es monótona).
    virtual bool quantityFromIndex20(double /*nD20*/, double& /*value*/) const { return false; }
    virtual std::string quantityName() const { return ""; }
    virtual std::string thermalKind() const { return "agua"; }  // material térmico: agua, aceite, miel…
};

using SamplePtr = std::shared_ptr<const Sample>;

class AirSample final : public Sample {
public:
    std::complex<double> index(double lambda_um, double T_C) const override;
    std::string describe() const override { return "aire (prisma seco)"; }
    std::string spec() const override { return "aire"; }
};

class WaterSample final : public Sample {
public:
    std::complex<double> index(double lambda_um, double T_C) const override;
    std::string describe() const override { return "agua pura (IAPWS R9-97)"; }
    std::string spec() const override { return "agua"; }
};

class SucroseSample final : public Sample {
public:
    explicit SucroseSample(double brix, double k = 0.0);
    std::complex<double> index(double lambda_um, double T_C) const override;
    std::string describe() const override;
    std::string spec() const override;
    double brix() const { return brix_; }
    bool quantityFromIndex20(double nD20, double& value) const override;
    std::string quantityName() const override { return "sacarosa (°Bx)"; }

private:
    double brix_, k_;
};

// Líquido genérico definido por nD a 20 °C, número de Abbe V (dispersión de Cauchy),
// coeficiente térmico dn/dT (1/K) y coeficiente de extinción k.
class AbbeSample final : public Sample {
public:
    AbbeSample(double nD20, double abbeV = 55.0, double dndT = -2.0e-4, double k = 0.0);
    std::complex<double> index(double lambda_um, double T_C) const override;
    std::string describe() const override;
    std::string spec() const override;

private:
    double nD_, V_, dndT_, k_, A_, B_;
};

// Disolución o líquido con nD20 tabulado frente a su concentración (tablas de manual), con la temperatura y
// la dispersión mezcladas por fracción en masa: n(λ, T) = n_tabla(c) + (1 − w)·[n_agua(λ, T) − n_agua(D, 20)]
//   + w·[B_s·(1/λ² − 1/λ_D²) + β_s·(T − 20)], donde w es la fracción en masa del soluto y B_s, β_s su
// dispersión (de su número de Abbe) y su dn/dT.
struct SampleCatalogEntry {
    std::string key, name, quantity, unit, source;
    double c_min = 0, c_max = 0, c_default = 0;
    std::vector<std::array<double, 2>> table;  // (c, nD20)
    double w_per_c = 0.01, w_offset = 0;       // w = w_offset + w_per_c·c
    double solute_n = 1.5, solute_V = 50, solute_dndT = -2e-4;
    double invert_max = 1e300;                 // la inversión n → c solo vale hasta aquí (tabla no monótona)
    std::string thermal = "agua";
};
const std::vector<SampleCatalogEntry>& sampleCatalog();

class TabulatedSample final : public Sample {
public:
    TabulatedSample(const SampleCatalogEntry& e, double c, double k = 0.0);
    std::complex<double> index(double lambda_um, double T_C) const override;
    std::string describe() const override;
    std::string spec() const override;
    bool quantityFromIndex20(double nD20, double& value) const override;
    std::string quantityName() const override { return e_.quantity.empty() ? "" : e_.quantity + " (" + e_.unit + ")"; }
    std::string thermalKind() const override { return e_.thermal; }
    double concentration() const { return c_; }
    const SampleCatalogEntry& entry() const { return e_; }

private:
    const SampleCatalogEntry& e_;
    double c_, k_, w_, Bs_;
};

// Especificaciones: "aire", "agua", "sacarosa:<°Bx>[:k]", "n:<nD>[:V[:dn/dT[:k]]]" y las del catálogo
// (glucosa:<%>, sal:<%>, agua_mar:<‰>, etanol:<%>, glicerina:<%>, miel:<% agua>, aceite_oliva, aceite_girasol).
SamplePtr makeSample(const std::string& spec);

}  // namespace ortmk
