// O_RTMk — modelos de muestra: índice complejo n(λ, T) + i·k relativo al aire.
#pragma once

#include <complex>
#include <memory>
#include <string>

#include "ortmk/Json.hpp"

namespace ortmk {

class Sample {
public:
    virtual ~Sample() = default;
    virtual std::complex<double> index(double lambda_um, double T_C) const = 0;
    virtual std::string describe() const = 0;
    virtual std::string spec() const = 0;  // texto que reconstruye la muestra con makeSample()
    double nD(double T_C = 20.0) const;    // parte real a 589,3 nm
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

// Especificaciones: "aire", "agua", "sacarosa:<°Bx>[:k]", "n:<nD>[:V[:dn/dT[:k]]]".
SamplePtr makeSample(const std::string& spec);

}  // namespace ortmk
