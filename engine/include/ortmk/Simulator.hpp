// O_RTMk — simulador del perfil del sensor lineal.
//
// Para cada píxel se integra sobre su ancho (submuestras) y sobre el espectro de la fuente:
//   u → ψ = ψ_a + atan(u/f) → θ(λ) = β + asin(sin ψ / n_p(λ)) →
//   E(θ, λ) = I(θ)·w(λ)·½ Σ_{s,p} T_pol(φ)² · R_pol(θ; n_p(λ), n_s(λ))
// (T: transmitancias de las caras de entrada y salida; R: reflectancia de Fresnel en la cara
// de medida, con reflexión total para θ > θ_c). Después se aplica la PSF gaussiana y el
// modelo del detector (disparo de Poisson, oscuridad, ruido de lectura, ADC).
#pragma once

#include <cstdint>
#include <random>
#include <vector>

#include "ortmk/Instrument.hpp"
#include "ortmk/Sample.hpp"

namespace ortmk {

struct Conditions {
    double sample_T_C = 20.0;
    double prism_T_C = 20.0;
};

struct Profile {
    std::vector<double> adu;  // cuentas por píxel
};

struct AcquireOptions {
    bool noise = true;
    bool dark_subtracted = false;  // true ⇒ el perfil ya no tiene la componente de oscuridad
    double exposure = 1.0;         // factor de exposición relativo a la referencia
};

class Simulator {
public:
    explicit Simulator(Instrument in);

    const Instrument& instrument() const { return in_; }

    // Irradiancia relativa por píxel, sin ruido (1 ≈ máximo de la referencia con aire).
    std::vector<double> irradiance(const Sample& s, const Conditions& c) const;
    // Lo mismo, solo para los píxeles [first, last).
    std::vector<double> irradiance(const Sample& s, const Conditions& c, int first, int last) const;
    // Cociente ideal muestra/referencia(aire) por píxel ≈ R(θ) promediada (lo que mide el instrumento).
    std::vector<double> idealRatio(const Sample& s, const Conditions& c) const;

    Profile acquire(const Sample& s, const Conditions& c, const AcquireOptions& o, std::mt19937_64& rng) const;
    Profile dark(const AcquireOptions& o, std::mt19937_64& rng) const;
    // Promedio de «frames» lecturas (la irradiancia se calcula una vez; cambia solo el ruido).
    Profile acquireAveraged(const Sample& s, const Conditions& c, const AcquireOptions& o, int frames, std::mt19937_64& rng) const;
    Profile darkAveraged(const AcquireOptions& o, int frames, std::mt19937_64& rng) const;
    // Electrones medios por píxel (sin oscuridad ni ruido) con la exposición dada.
    std::vector<double> electrons(const Sample& s, const Conditions& c, double exposure = 1.0) const;

    double illumination(double theta) const;  // perfil angular I(θ), máximo 1

private:
    Instrument in_;
    double airNorm_ = 1.0;
    double illumCenter_ = 0.0, illumHalf_ = 1.0;  // perfil angular de la iluminación (rad)
    struct Line {
        double lambda_um, weight;
    };
    std::vector<Line> spectrum_;
    std::vector<double> psi_;  // ψ de cada submuestra (píxel-major)

    std::vector<double> rawIrradiance(const Sample& s, const Conditions& c, int first, int last) const;
    Profile digitize(const std::vector<double>& e_mean, const AcquireOptions& o, std::mt19937_64& rng) const;
};

// Convolución con una gaussiana de σ píxeles (bordes replicados).
std::vector<double> gaussianBlur(const std::vector<double>& x, double sigma);

}  // namespace ortmk
