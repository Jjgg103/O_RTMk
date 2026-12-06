// O_RTMk — celda de cilindros concéntricos del M3 ultra: modelo térmico axisimétrico (r, z) con dos
// lazos de control, presión de la muestra encerrada y señal de los piezoeléctricos.
//
// Geometría: regiones rectangulares en (r, z) (mm), cada una con un rol y un material; las que se
// declaran después tapan a las anteriores y lo que no cubre ninguna es aire. Típicamente: la muestra en
// el cilindro interior (cobre), un hueco de gas, el cilindro exterior (aluminio), aislante y el prisma
// debajo, en contacto con la muestra por su cara de medida.
//
// Volúmenes finitos sobre anillos: C_i dT_i/dt = Σ_j G_ij (T_j − T_i) + G_ext,i (T_aire − T_i) + S_i,
// con G de las caras radiales (2πr·dz) y axiales (π(r₁² − r₀²)), conducción por la mitad de cada celda
// y resistencias de contacto entre roles. El gas del hueco conduce (sin convección: el número de
// Rayleigh de un hueco de 1–2 mm es mínimo) y suma la radiación entre las paredes como una
// conductividad equivalente. Euler implícito con gradiente conjugado.
//
// Control: (1) la Peltier saca calor de la región «frio» del cilindro exterior (modelo físico del
// módulo, cara caliente en un disipador pasivo concentrado) para dejarlo unos grados por debajo de la
// consigna, con un PID sobre el termistor exterior; (2) el láser calienta la banda absorbente del
// cilindro interior con un PID sobre el termistor interior, que es el que fija la temperatura de la
// muestra. Un láser solo puede calentar: por eso la Peltier deja el exterior por debajo.
//
// Presión: al cerrar las válvulas, la muestra queda encerrada con una membrana de compensación;
// ΔP = α·V·ΔT̄ / (κ·V + C_membrana). El sensor piezorresistivo mide la presión estática y los
// piezoeléctricos, solo sus cambios (filtro paso alto de constante τ = R·C).
#pragma once

#include <limits>
#include <map>
#include <string>
#include <vector>

#include "ortmk/Json.hpp"

namespace ortmk {

struct CellRegion {
    std::string role, material;
    double r0 = 0, r1 = 0, z0 = 0, z1 = 0;  // mm
    double emissivity_gap = 0;              // gases: emisividad efectiva de las paredes del hueco
};

struct CellPid {
    double setpoint = 20.0;  // °C (en la Peltier: consigna interior − desfase)
    double kp = 1, ki = 0, kd = 0;
    double out_min = 0, out_max = 1;
};

struct CellProbe {
    double r = 0, z = 0;      // mm
    double noise_mK = 0.3;    // ruido por lectura (σ)
    double tau_s = 1.0;       // constante de tiempo de la sonda
    double accuracy_C = 0.01; // exactitud tras calibrar (informativa, para el presupuesto)
    std::string model;
};

struct CellConfig {
    std::string name;
    std::vector<CellRegion> regions;
    double dr_mm = 0.1, dz_mm = 0.1;
    double h_ext = 10.0;                    // W/m²K, convección natural + radiación hacia el aire
    std::map<std::string, double> contact;  // "a|b" → m²K/W
    // Láser de control.
    double laser_max_W = 0.4;
    double laser_absorptance = 0.9;         // de la banda absorbente
    int laser_beams = 2;
    double laser_wavelength_nm = 808;
    double laser_efficiency = 0.35;         // potencia óptica / eléctrica del diodo
    CellPid laser_pid{20.0, 0.5, 0.01, 0.0, 0.0, 0.4};
    // Peltier y disipador pasivo (sin ventilador).
    double tec_imax_A = 2.0, tec_vmax_V = 3.8, tec_dtmax_K = 68, tec_th_K = 300;
    double tec_v_limit_V = 3.8, tec_r_driver_ohm = 0.2;
    double sink_C_J_K = 40, sink_R_K_W = 6.0;
    double peltier_offset_K = 1.5;          // el exterior queda a consigna − desfase
    CellPid peltier_pid{18.5, 2.0, 0.02, 0.0, -3.0, 3.0};  // calor hacia el cilindro exterior (W)
    CellProbe probe_in, probe_out;
    // Presión.
    double membrane_compliance_m3_Pa = 1.5e-14;
    double fill_pressure_hPa = 1013.25;     // absoluta al cerrar las válvulas
    double static_sensor_accuracy_hPa = 5.0, static_sensor_noise_hPa = 0.5;
    std::string static_sensor_model;
    double piezo_tau_s = 1.0, piezo_mV_per_hPa = 2.0, piezo_noise_mV = 0.2, piezo_threshold_mV = 3.0;
    std::string piezo_model;
    // Serpentín de entrada: capilar enrollado en el cilindro exterior por el que entra la muestra. La deja
    // a T_ext + (T_entrada − T_ext)·e^(−NTU) y le quita ese calor al cilindro exterior durante el llenado.
    double coil_ntu = 0, fill_time_s = 10;
    // Electrónica (para el aire alrededor y el consumo).
    double electronics_W = 1.0, air_rise_K_W = 0.3, supply_V = 5.0;

    static CellConfig fromJson(const json::Value& v);
};

struct CellEvent {
    double t = 0;             // s
    std::string kind;         // «golpe», «burbuja», «bomba»…
    double amplitude_hPa = 0; // pico del transitorio
    double width_s = 0.05;
};

struct CellScenario {
    double T_ambient = 28.0;
    double T_sample0 = 8.0;          // muestra recién inyectada (de la nevera)
    double T_initial = std::numeric_limits<double>::quiet_NaN();  // resto de la celda (NaN ⇒ consigna)
    std::string sample = "sacarosa:20";
    double duration_s = 900, dt_s = 0.25;
    double t_close_s = 5.0;          // cierre de las válvulas (presión encerrada desde aquí)
    double target_brix = 0.005;      // error tolerado para dar la medida por buena (°Bx)
    int snapshots = 31;
    unsigned seed = 7;
    std::vector<CellEvent> events;

    static CellScenario fromJson(const json::Value& v);
};

struct CellResult {
    int nr = 0, nz = 0;
    double dr = 0, dz = 0;
    std::vector<std::string> roles;  // rol de cada región de la malla
    std::vector<int> cell_role;      // índice en roles (−1 = aire), nr·nz, fila j = z
    std::vector<double> snapshot_t;
    std::vector<std::vector<float>> snapshots;
    std::vector<double> t, T_probe_in, T_probe_out, T_read_in, T_read_out, T_contact, T_sample_mean, T_prism, T_gas,
        T_outer, T_sink, T_air, laser_W, peltier_W, peltier_I_A, peltier_elec_W, P_hPa, P_read_hPa, piezo_mV, error_n, error_brix;
    std::vector<std::pair<double, std::string>> piezo_detections;  // instante y evento más cercano
    std::map<std::string, double> volume_cm3;                      // por rol
    // Resumen del último 20 %.
    double gradient_mean_C = 0, contact_std_mK = 0, prism_offset_C = 0, laser_mean_W = 0, peltier_elec_mean_W = 0,
           sink_T_C = 0, total_W = 0, P_mean_hPa = 0, P_std_hPa = 0, dn_dT = 0, dn_dP_per_bar = 0, t_ready_s = -1,
           error_final_brix = 0, laser_saturated_frac = 0, peltier_saturated_frac = 0, G_gas_W_K = 0;
    double sample_volume_uL = 0, alpha_l = 0, kappa_l = 0, T_sample_in_C = 0;
    bool laser_saturated = false;
    std::string sample;
    json::Value toJson(bool include_snapshots = true) const;
};

CellResult simulateCell(const CellConfig& c, const CellScenario& s);

// Coeficiente de dilatación térmica volumétrica de la muestra a 20 °C (1/K), aproximado.
double liquidExpansion(const std::string& sample_spec);

}  // namespace ortmk
