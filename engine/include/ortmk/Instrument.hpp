// O_RTMk — descripción del refractómetro de ángulo crítico (luz reflejada) y su diseño óptico.
//
// Geometría (plano de incidencia, mm): la cara de medida del prisma está en y = 0 y la muestra en
// y > 0. Las caras de entrada (izquierda) y de salida (derecha) forman el ángulo β con la cara de
// medida. Un rayo que se refleja en la cara de medida con ángulo interno θ llega a la cara de
// salida con φ = θ − β y sale al aire con sin ψ = n_p sin φ. Una lente de focal f, con el eje
// inclinado ψ_a respecto a la normal de salida y enfocada a infinito, lleva cada ángulo ψ a la
// posición u = f·tan(ψ − ψ_a) del sensor lineal (píxel p = p0 + u/paso).
#pragma once

#include <string>

#include "ortmk/Json.hpp"
#include "ortmk/Optics.hpp"

namespace ortmk {

struct PrismConfig {
    std::string glass = "N-SF11";
    double beta_deg = 52.9;       // ángulo entre la cara de medida y las caras de entrada/salida
    double top_width_mm = 20.0;   // longitud de la cara de medida
    double height_mm = 8.0;
    double depth_mm = 10.0;       // espesor perpendicular al plano de incidencia (CAD)
    SchottThermal thermal;        // si no es cero, sustituye al del catálogo
};

struct SourceConfig {
    double center_nm = 589.3;     // LED + filtro interferencial
    double fwhm_nm = 10.0;
    int spectral_samples = 9;
    double angular_center_deg = 0;     // 0 ⇒ β (centro del rango)
    double angular_halfwidth_deg = 0;  // 0 ⇒ automático (rango + 20 %)
    int flatness = 4;                  // orden del perfil angular 1/(1 + x^(2m))
    double distance_mm = 25.0;         // del punto de entrada del rayo axial al LED (CAD)
    double spot_halfwidth_mm = 2.0;    // semiancho de la zona iluminada en la cara de medida
};

struct LensConfig {
    double focal_mm = 64.0;
    double axis_deg = 0.0;        // ψ_a: inclinación del eje respecto a la normal de salida
    double aperture_mm = 12.7;
    double distance_mm = 15.0;    // del punto de salida del rayo axial a la lente
    double blur_px = 1.0;         // σ de la PSF (desenfoque + difusión de carga), píxeles
};

struct SensorConfig {
    std::string model = "TCD1304";
    int pixels = 3648;
    double pitch_um = 8.0;
    double center_px = -1;        // píxel del eje óptico p0 (< 0 ⇒ centro del sensor)
    // Parámetros electrónicos ilustrativos: sustituir por los de la hoja de datos/medidos.
    double full_well_e = 1.0e5;
    double read_noise_e = 40.0;
    double dark_e = 300.0;
    int adc_bits = 12;
    double peak_fraction = 0.7;   // señal de la referencia (aire) respecto al pozo lleno
    int subsamples = 4;           // submuestras por píxel (integración sobre su ancho)

    double p0() const { return center_px >= 0 ? center_px : 0.5 * (pixels - 1); }
    double pitch_mm() const { return pitch_um * 1e-3; }
    double length_mm() const { return pixels * pitch_mm(); }
};

SensorConfig sensorPreset(const std::string& model);  // TCD1304, ILX554B, TSL1401

struct Instrument {
    PrismConfig prism;
    SourceConfig source;
    LensConfig lens;
    SensorConfig sensor;
    double n_min = 1.30, n_max = 1.54;  // rango de diseño (informativo)

    const Glass& glass() const;
    double beta() const { return prism.beta_deg * kDeg; }
    double psiAxis() const { return lens.axis_deg * kDeg; }
    double lambda0_um() const { return source.center_nm * 1e-3; }

    double prismIndex(double lambda_um, double T_C) const;

    // Correspondencias del modelo analítico.
    double pixelToExitAngle(double px) const;
    double exitAngleToPixel(double psi) const;
    double exitToInternal(double psi, double np) const;    // θ (NaN si imposible)
    double internalToExit(double theta, double np) const;  // ψ (NaN si reflexión total en la salida)
    double pixelToIndex(double px, double lambda_um, double T_prism) const;
    double indexToPixel(double n, double lambda_um, double T_prism) const;  // NaN si fuera del sensor/rango
    double indexPerPixel(double n, double lambda_um, double T_prism) const; // dn/dp

    // Rango de índices que cubre el sensor completo.
    std::pair<double, double> sensorRange(double lambda_um, double T_prism) const;

    json::Value toJson() const;
    static Instrument fromJson(const json::Value& v);
};

struct DesignRequest {
    double n_min = 1.30, n_max = 1.54;
    std::string glass = "N-SF11";
    double center_nm = 589.3;
    std::string sensor = "TCD1304";
    double fill = 0.9;            // fracción del sensor que ocupa el rango
    double top_width_mm = 20.0;
};

// Diseño de primer orden: β centra el rango de ángulos críticos, ψ_a centra el rango de salida y
// f hace que el rango ocupe la fracción «fill» del sensor.
Instrument designInstrument(const DesignRequest& r);
// Instrumento de referencia del proyecto: designInstrument(DesignRequest{}).
Instrument defaultInstrument();

}  // namespace ortmk
