// O_RTMk — del perfil del sensor al índice de refracción: normalización con la referencia (prisma
// seco) y la oscuridad, detección del borde claro/oscuro, conversión a n, compensación de
// temperatura (ATC) y °Brix; calibración con patrones.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "ortmk/Instrument.hpp"
#include "ortmk/Json.hpp"
#include "ortmk/Sample.hpp"
#include "ortmk/Simulator.hpp"

namespace ortmk {

enum class EdgeMethod { Gradient, Threshold, Model };
EdgeMethod parseEdgeMethod(const std::string& s);  // "gradiente", "umbral", "modelo"
std::string edgeMethodName(EdgeMethod m);

enum class Atc { None, Water };
Atc parseAtc(const std::string& s);  // "ninguna", "agua"
std::string atcName(Atc a);

struct AnalysisOptions {
    EdgeMethod method = EdgeMethod::Gradient;
    Atc atc = Atc::Water;
    double smooth_px = 0.0;           // σ del suavizado antes de derivar (≤ 0 ⇒ automático)
    double min_reference = 0.05;      // píxeles con referencia < este % del máximo se descartan
    int model_window_px = 0;          // semiventana del ajuste del modelo (0 ⇒ automático)
    double model_abbe = 55.0;         // dispersión supuesta de la muestra en el ajuste del modelo
};

// Cociente (muestra − oscuridad)/(referencia − oscuridad).
struct Ratio {
    std::vector<double> r;
    std::vector<char> valid;
};
Ratio normalizeProfile(const Profile& sample, const Profile& reference, const Profile& dark, double minReference);

struct Edge {
    bool ok = false;
    double pixel = 0;
    double low = 0, high = 0;   // mesetas a cada lado del borde
    double width_px = 0;        // anchura 10–90 %
    std::string message;
};
// smooth_px ≤ 0 ⇒ σ automático (anchura 10–90 % del borde / 6).
Edge findEdgeGradient(const Ratio& ratio, double smooth_px);
Edge findEdgeThreshold(const Ratio& ratio, double smooth_px);

double atcTo20(double nT, double T_C, Atc atc, double lambda_um);

struct Reading {
    bool ok = false;
    std::string message;
    EdgeMethod method = EdgeMethod::Gradient;
    Atc atc = Atc::Water;
    double sample_T_C = 20, prism_T_C = 20;
    double edge_px = 0;
    double n_T = 0;        // índice a la temperatura de la muestra (λ0)
    double n_20 = 0;       // índice compensado a 20 °C
    double brix = 0;       // °Bx (ICUMSA) a partir de n_20; NaN fuera de tabla
    double theta_c_deg = 0;
    double dn_dpx = 0;     // sensibilidad local
    double contrast = 0;   // high − low del borde
    double width_px = 0;
    json::Value toJson() const;
};

class Refractometer {
public:
    explicit Refractometer(Instrument calibrated);
    const Instrument& instrument() const { return in_; }

    Reading analyze(const Profile& sample, const Profile& reference, const Profile& dark, const Conditions& c,
                    const AnalysisOptions& o) const;
    // Índice que corresponde a un píxel de borde (λ0, temperatura del prisma).
    double indexAtPixel(double edge_px, double prism_T_C) const;

    // Ajuste del modelo físico al cociente medido: devuelve n a la temperatura de medida.
    double fitModel(const Ratio& ratio, double n_guess, const Conditions& c, const AnalysisOptions& o) const;

private:
    Instrument in_;
    std::shared_ptr<Simulator> sim_;
};

// ---- calibración ----------------------------------------------------------------------
struct Standard {
    SamplePtr sample;            // índice conocido: sample->index(λ0, T).real()
    Conditions conditions;
    Profile profile, reference, dark;
};

struct CalibrationResult {
    Instrument instrument;       // instrumento con los parámetros ajustados
    EdgeMethod method = EdgeMethod::Gradient;
    std::vector<std::string> parameters;
    std::vector<double> before_n, after_n;  // error (n medido − n patrón) antes y después
    double rms_after = 0;
    int iterations = 0;
    json::Value toJson() const;
};

// Parámetros ajustables: "pixel_eje", "focal_mm", "beta_deg". Si la lista está vacía se eligen
// según el número de patrones: 1 → p0; 2–3 → p0 + f; ≥ 4 → p0 + f + β. (p0 y β desplazan el
// borde casi igual: ajustar los dos con pocos patrones amplifica el ruido.)
CalibrationResult calibrate(const Instrument& nominal, const std::vector<Standard>& standards, const AnalysisOptions& o,
                            std::vector<std::string> parameters = {});

}  // namespace ortmk
