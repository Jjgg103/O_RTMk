// O_RTMk — modelo térmico transitorio sobre la sección del CAD (plano de incidencia, y = 0).
//
// Volúmenes finitos en una malla regular de lado dx; cada celda pertenece a una pieza del CAD
// (prisma, muestra, base/placa, termómetro) y tiene su material. Ecuación de la energía
//   C_i dT_i/dt = Σ_j G_ij (T_j − T_i) − (G_conv + G_rad)(T_i − T_a) − q_evap,i + S_i ,
// con C_i = ρ c V_i, conductancias entre celdas con resistencia de contacto entre piezas,
// convección natural, radiación linealizada, evaporación en la superficie libre de la muestra
// (analogía de Lewis) y fuentes (potencia, flujo o temperatura impuesta). Las caras en ±y de las
// piezas sólidas pierden calor como aletas (modelo cuasi-3D). Integración implícita (Euler hacia
// atrás) con gradiente conjugado precondicionado.
#pragma once

#include <limits>
#include <map>
#include <string>
#include <vector>

#include "ortmk/Design.hpp"
#include "ortmk/Json.hpp"

namespace ortmk {

struct ThermalMaterial {
    std::string name;
    double k = 1;      // W/(m·K)
    double rho = 1000; // kg/m³
    double c = 1000;   // J/(kg·K)
    double emissivity = 0.9;
    double diffusivity() const { return k / (rho * c); }
};

const std::vector<ThermalMaterial>& thermalCatalog();
// Material por nombre; acepta también especificaciones de muestra (agua, sacarosa:<°Bx>, n:…).
ThermalMaterial thermalMaterial(const std::string& name);

struct HeatSource {
    // temperatura (°C), potencia (W), flujo (W/m² en caras al aire) o disipador (valor = resistencia
    // térmica aletas–aire en K/W: la región pierde (T media − T aire)/R).
    std::string type = "potencia";
    std::string role;               // pieza afectada ("" ⇒ cualquiera dentro de la región)
    bool has_region = false;
    double x0 = 0, z0 = 0, x1 = 0, z1 = 0;  // rectángulo en mm
    double value = 0;
    double t_on = 0, t_off = std::numeric_limits<double>::infinity();
    std::string label;
};

struct ThermalScenario {
    double T_ambient = 22.0;
    double relative_humidity = 0.5;
    double h_conv = 8.0;          // W/(m²·K), convección natural
    double duration_s = 600.0;
    double dt_s = 0.5;
    double dx_mm = 0.4;
    int snapshots = 61;
    std::string sample = "agua";
    double T_sample0 = std::numeric_limits<double>::quiet_NaN();  // NaN ⇒ ambiente
    std::map<std::string, double> T_initial;                       // por rol
    bool lid = false;             // tapa sobre el pocillo: sin evaporación, h = 2 W/m²K
    bool evaporation = true;
    bool radiation = true;
    double laser_absorptance = 0.0;  // fracción absorbida de la luz que entra en la muestra
    std::map<std::string, double> contact_resistance;   // "base|prisma" → m²K/W
    std::map<std::string, std::string> material_override;  // rol → material
    std::vector<HeatSource> sources;
    // Mejillas: piezas metálicas que abrazan las caras ±y de una pieza («prisma») y están unidas a otra
    // («base»). Esas caras dejan de perder calor al aire y se acoplan con la temperatura media de la otra
    // pieza; las mejillas pierden calor al aire con su propia área (a cargo de la pieza a la que van unidas).
    std::map<std::string, std::string> clamps;      // rol abrazado → rol al que van unidas
    double clamp_contact_m2K_W = 1e-4;              // pasta térmica entre mejilla y cara
    double clamp_area_mm2 = 0;                      // área al aire de las mejillas (0 ⇒ 4 × área de la sección)
    double clamp_emissivity = 0.8;                  // aluminio anodizado
    // Puentes 3D: si una pieza aparece en la sección partida en varias regiones (placa con el pocillo
    // pasante), en 3D el material rodea el hueco y las une. Se acoplan sus temperaturas medias con
    // G = k·h·(Y − g)/(π·g/2): h solape en z, Y extensión en y de la pieza, g hueco entre regiones.
    bool bridges_3d = true;
    // Anclajes del diseño (panel, tacos, soportes que tocan piezas térmicas): nudos concentrados con su
    // capacidad calorífica y su pérdida al aire. La resistencia de contacto sale de «resistencias_contacto»
    // (p. ej. "base|panel"); por defecto, contacto seco (1e-3 m²K/W).
    bool anchors = true;
    bool control = true;          // si el diseño tiene control (Peltier/resistencia), activar su PID
    double control_from_s = 0.0;  // el PID arranca en este instante
    // Calor de la electrónica: cada placa disipa lo que consume (W). Ese calor sube con el aire y calienta
    // el que rodea la óptica: T aire = T ambiente + air_rise_K_W · (Σ electrónica + pérdidas del driver),
    // con un retardo de primer orden air_tau_s. air_rise_K_W es un supuesto que depende de dónde estén
    // las placas respecto a la óptica (0 si están por encima o en otro compartimento).
    std::vector<std::pair<std::string, double>> electronics;  // (componente, W)
    double air_rise_K_W = 0.0;
    double other_consumption_W = 0.0;  // consumo cuyo calor no llega a la óptica (ventilador del disipador)
    double air_tau_s = 120.0;
    double supply_V = 12.0;       // tensión de la fuente, para la corriente del balance eléctrico
    std::string thermometer_location = "cad";  // "cad" (posición del CAD) o "muestra"
    double thermometer_offset_C = 0.0;

    static ThermalScenario fromJson(const json::Value& v);
    json::Value toJson() const;
    double contactResistance(const std::string& a, const std::string& b) const;
};

struct ThermalPartInfo {
    std::string name, role, material;
    ThermalMaterial props;
    double area_mm2 = 0, depth_mm = 0, volume_cm3 = 0, mass_g = 0, heat_capacity_J_K = 0;
    double T0 = 0;
};

struct ThermalResult {
    // Malla.
    int nx = 0, nz = 0;
    double x0 = 0, z0 = 0, dx = 0;  // mm
    std::vector<int> cell_part;     // −1 = aire
    std::vector<ThermalPartInfo> parts;
    // Campos.
    std::vector<double> snapshot_t;
    std::vector<std::vector<float>> snapshots;
    // Series temporales.
    std::vector<double> t;
    std::vector<std::vector<double>> part_mean_T, part_stored_J, part_conv_W, part_rad_W, part_evap_W, part_source_W;
    struct Flow {
        int a = 0, b = 0;           // índices de pieza; W > 0 ⇒ de a hacia b
        std::vector<double> W;
    };
    std::vector<Flow> flows;
    std::vector<double> T_contact, T_probe, T_reading, balance_J;
    // Acoplamiento con la medida.
    std::string sample;
    double brix_true = 0, nD20_true = 0;
    std::vector<double> nD_true, nD20_est, brix_est;
    double t_brix_ok = -1;          // a partir de aquí |error| < 0,1 °Bx de forma permanente
    double contact_zone_x0 = 0, contact_zone_x1 = 0;
    double laser_W_into_sample = 0;
    // Control: potencia del actuador (W, > 0 hacia la placa) y su resumen.
    std::vector<double> control_W, control_elec_W;       // calor hacia la placa y potencia eléctrica
    double control_peak_W = 0, control_mean_last_W = 0;   // máximo |P| y media en el último 20 %
    double control_elec_peak_W = 0;
    // Peltier con modelo físico: corriente, eficiencia (calor bombeado / potencia eléctrica) y saturación.
    std::vector<double> control_I_A, T_air;
    double control_elec_mean_last_W = 0, control_cop_last = 0, control_I_peak_A = 0, control_saturated_frac = 0;
    double driver_loss_mean_last_W = 0, sink_T_last_C = 0, sink_removed_last_W = 0;
    double electronics_W = 0, T_air_last_C = 0;
    double T_contact_spread_last = 0;                      // máx − mín de T contacto en el último 20 %
    struct AnchorInfo {
        std::string name, role, material;
        double mass_g = 0, heat_capacity_J_K = 0, G_contact_W_K = 0, G_air_W_K = 0;
        std::vector<std::string> touches;
        double T0 = 0, T_last = 0, W_last = 0;            // W_last: calor que recibe de las piezas al final
    };
    std::vector<AnchorInfo> anchors;
    ThermalScenario scenario;
    json::Value toJson(bool include_snapshots = true) const;
};

ThermalResult simulateThermal(const Design& d, const ThermalScenario& s);

// Presión de vapor de saturación (Pa), fórmula de Magnus (−45…60 °C).
double saturationPressure(double T_C);

}  // namespace ortmk
