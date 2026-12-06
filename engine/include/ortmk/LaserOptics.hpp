// O_RTMk — óptica del modelo con láser (M1): un haz láser atraviesa una varilla de vidrio que lo
// abre en abanico, entra en el prisma, se refleja en la cara de medida (reflexión total por encima
// de θc) y sale hacia una pantalla con regla, donde se lee a ojo la posición del borde claro/oscuro.
//
// Todo se traza sobre la geometría del CAD (polígono real del prisma, posición del láser, de la
// varilla y de la pantalla), con Fresnel por polarización en cada superficie.
#pragma once

#include <deque>
#include <limits>
#include <string>
#include <vector>

#include "ortmk/Design.hpp"
#include "ortmk/Json.hpp"
#include "ortmk/Sample.hpp"

namespace ortmk {

struct LaserRay {
    std::vector<Vec2> path;
    std::string status;    // pantalla, fuera_pantalla, cara_seca, contacto_<rol>, varilla, sin_prisma, perdido
    double theta = 0;      // ángulo interno en la cara de medida (rad), si llega a la muestra
    double hit_x = 0;      // punto de la cara de medida
    double s = 0;          // posición en la regla (mm), si llega a la pantalla
    double weight = 0;     // peso gaussiano dentro del haz
    double power = 0;      // fracción de potencia que llega (Fresnel, polarización)
    double into_sample = 0;  // fracción que entra en la muestra (calienta si la muestra absorbe)
};

struct ScreenProfile {
    std::vector<double> s, intensity;  // intensidad relativa (máx. 1)
};

struct LaserResult {
    double lambda_nm = 0, n_prism = 0, n_sample = 0;
    double theta_c_deg = 0;
    double edge_s = 0;             // borde predicho en la regla (mm); NaN fuera de rango
    double edge_width_mm = 0;      // anchura 10–90 % de la transición en el perfil (incluye la subida de Fresnel)
    double edge_blur_mm = 0;       // desenfoque del quiebre: geométrico (rayos de igual θ) + divergencia
    double edge_div_mm = 0;        // parte debida a la divergencia del láser (σ, mm)
    double profile_peak = 0;       // máximo del perfil antes de normalizar (por unidad de peso del haz)
    double dn_ds = 0;              // sensibilidad (por mm)
    double theta_min_deg = 0, theta_max_deg = 0;  // ángulos que cubre el abanico en la muestra
    double n_min = 0, n_max = 0;   // rango medible con la pantalla actual
    double power_into_sample = 0;  // fracción de la potencia del láser que entra en la muestra
    double hit_x_min = 0, hit_x_max = 0;  // zona iluminada de la cara de medida (mm)
    std::vector<LaserRay> rays;    // subconjunto para dibujar
    ScreenProfile profile;
    json::Value toJson() const;
};

class LaserRefractometer {
public:
    explicit LaserRefractometer(Design d);
    const Design& design() const { return d_; }

    double prismIndex(double lambda_nm, double T_prism) const;

    // Simulación completa para una muestra (n_rays rayos repartidos en el haz).
    LaserResult simulate(const Sample& s, double T_sample, double T_prism, int n_rays = 4001, int n_draw = 41) const;

    // Correspondencia θ ↔ s del abanico (rayos medios), a una λ y temperatura del prisma.
    double screenForIndex(double n, double lambda_nm, double T_prism) const;
    double indexForScreen(double s, double lambda_nm, double T_prism) const;
    // Desenfoque geométrico (σ de s, mm) de los rayos que llegan con ángulo θ.
    double screenBlur(double theta, double lambda_nm, double T_prism) const;

private:
    Design d_;
    const DesignPart* prism_;
    struct Map {
        double lambda_nm = 0, T = 0;
        std::vector<double> theta, s, sigma;  // ordenados por θ; sigma: dispersión de s a θ fijo
    };
    mutable std::deque<Map> cache_;  // deque: las referencias devueltas siguen siendo válidas
    const Map& mapping(double lambda_nm, double T_prism) const;
    std::vector<LaserRay> trace(const Sample* s, double T_sample, double lambda_nm, double T_prism, int n_rays) const;
};

// ---- detector de línea (M2) ---------------------------------------------------------------------
// Monte Carlo de la medida con el sensor: referencia con el prisma seco, oscuridad y muestra, cada una
// promediando «frames» lecturas con ruido de disparo, de lectura y cuantización; el moteado residual
// se aplica a la muestra. El borde se localiza en el cociente por el máximo del gradiente (sub-píxel).
struct DetectorResult {
    bool ok = false;
    std::string message;
    double edge_true_px = 0;     // píxel del borde (ángulo crítico, rayos medios)
    double edge_ideal_px = 0;    // lo que encuentra el método sin ruido
    double edge_mean_px = 0, edge_std_px = 0;  // media y desviación típica con ruido
    int trials = 0, failures = 0;
    double dn_dpx = 0;           // sensibilidad
    double signal_e = 0;         // electrones en la meseta clara de la muestra (por lectura)
    double snr = 0;              // señal/ruido en la meseta, por lectura
    double width_px = 0;         // anchura 10–90 % del borde en el cociente
    std::vector<double> ratio_ideal, ratio_noisy;  // cociente por píxel (para dibujar)
    // Solo en el instrumento de luz reflejada (M3), que convierte cada lectura en índice:
    std::string method;          // método del borde
    int frames = 0;              // lecturas promediadas
    double n_true = std::numeric_limits<double>::quiet_NaN();  // índice de la muestra (λ0, T)
    double n_mean = std::numeric_limits<double>::quiet_NaN(), n_std = std::numeric_limits<double>::quiet_NaN();
    double brix_mean = std::numeric_limits<double>::quiet_NaN(), brix_std = std::numeric_limits<double>::quiet_NaN();
    double range_n_min = 0, range_n_max = 0;  // índices que cubre el sensor
    json::Value toJson(bool profiles = false) const;
};

DetectorResult simulateDetector(const LaserRefractometer& lr, const Sample& s, double T_sample, double T_prism, int trials = 200,
                                unsigned seed = 12345);

// ---- lectura con regla -------------------------------------------------------------------------
struct RulerReading {
    double s_mm = 0;       // posición del borde leída
    double T_C = 20;       // temperatura indicada por el termómetro
};

struct RulerCalibration {
    bool has_water = false;
    RulerReading water;                    // cero con agua
    bool has_second = false;
    RulerReading second;                   // segundo patrón (p. ej. almíbar pesado)
    std::string second_spec;               // especificación de la muestra del segundo patrón
};

struct RulerResult {
    double offset_mm = 0, scale = 1;       // s_modelo = s0 + escala·(s_leída − s0) + desfase
    double n_lambda_T = 0;                 // índice a λ del láser y T
    double nD_T = 0;                       // a 589,3 nm y T (dispersión del agua)
    double nD20 = 0;                       // compensado a 20 °C (ATC agua)
    double brix = 0;
    json::Value toJson() const;
};

RulerResult interpretRuler(const LaserRefractometer& lr, const RulerReading& sample, const RulerCalibration& cal);

// ---- presupuesto de incertidumbre ---------------------------------------------------------------
struct UncertaintyItem {
    std::string name;
    double u_n = 0;     // contribución típica en índice
    std::string note;
};
struct UncertaintyBudget {
    std::vector<UncertaintyItem> items;
    double u_n = 0, U_n = 0;      // típica combinada y expandida (k = 2)
    double u_brix = 0, U_brix = 0;
    double n = 0, brix = 0;
    json::Value toJson() const;
};
// gradient_C: diferencia típica entre el termómetro y la cara de medida (del modelo térmico).
UncertaintyBudget uncertaintyBudget(const LaserRefractometer& lr, const Sample& s, double T_C, double gradient_C);

}  // namespace ortmk
