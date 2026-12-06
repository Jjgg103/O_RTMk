#include "ortmk/Pressure.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ortmk/Optics.hpp"

namespace ortmk {

namespace {
std::string num(double x, int dec) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", dec, x);
    return buf;
}
}  // namespace

double airIndexAt(double lambda_um, double T_C, double P_Pa) {
    const double n0 = airIndex(lambda_um);  // 15 °C, 101 325 Pa
    return 1.0 + (n0 - 1.0) * (P_Pa / kStandardPressure_Pa) * (288.15 / (T_C + 273.15));
}

double airIndexdP(double lambda_um, double T_C, double P_Pa) { return (airIndexAt(lambda_um, T_C, P_Pa) - 1.0) / P_Pa; }

double airIndexdT(double lambda_um, double T_C, double P_Pa) { return -(airIndexAt(lambda_um, T_C, P_Pa) - 1.0) / (T_C + 273.15); }

double liquidCompressibility(const Sample& s) {
    constexpr double kWater = 4.59e-10;
    if (const auto* su = dynamic_cast<const SucroseSample*>(&s)) return kWater * std::max(0.3, 1.0 - 0.0085 * su->brix());
    if (const auto* t = dynamic_cast<const TabulatedSample*>(&s)) {
        const auto& e = t->entry();
        const double w = std::clamp(e.w_offset + e.w_per_c * t->concentration(), 0.0, 1.0);
        double ks = 2.5e-10;                                  // azúcares
        if (e.thermal == "etanol") ks = 1.12e-9;
        else if (e.thermal == "glicerina") ks = 2.1e-10;
        else if (e.thermal == "aceite") ks = 6.0e-10;
        else if (e.thermal == "miel") ks = 2.5e-10;
        else if (e.key != "glucosa") return kWater * std::max(0.3, 1.0 - 1.4 * w);  // sales: menos compresible
        return (1 - w) * kWater + w * ks;
    }
    return kWater;  // agua, n:… y lo demás
}

double indexPressureCoefficient(double n, double kappa_T) { return (n * n - 1.0) * (n * n + 2.0) / (6.0 * n) * kappa_T; }

double pressureAtAltitude(double h) { return kStandardPressure_Pa * std::pow(1.0 - 2.25577e-5 * h, 5.25588); }

void addPressureItems(UncertaintyBudget& b, const Sample& s, double n, const PressureOptions& o) {
    const double sq3 = std::sqrt(3.0);
    const double l = kSodiumD_um, T = 20.0, P = kStandardPressure_Pa;
    const double dnadP = airIndexdP(l, T, P), dnadT = airIndexdT(l, T, P);
    const double kap = liquidCompressibility(s);
    const double dnsdP = indexPressureCoefficient(n, kap);
    const double dP = (o.barometer ? o.barometer_hPa : o.air_change_hPa) * 100.0;
    const double dTa = o.barometer ? o.barometer_C : o.air_change_C;
    const double c = std::fabs(o.air_coupling);
    // Aire: presión y temperatura (independientes). En celda abierta, la muestra sigue a la presión de la
    // sala con el signo contrario al del aire (más presión: sube el índice de la muestra y el del aire).
    const double uP = o.sealed ? c * dnadP * dP : std::fabs(c * dnadP - dnsdP) * dP;
    const double uT = c * dnadT * dTa;
    const std::string how = o.barometer ? "corregido con el sensor ambiental (±" + num(o.barometer_hPa, 2) + " hPa, ±" + num(o.barometer_C, 1) + " °C)"
                                        : "sin sensor: ±" + num(o.air_change_hPa, 0) + " hPa y ±" + num(o.air_change_C, 0) + " °C desde la calibración";
    b.items.push_back({o.sealed ? "índice del aire (presión y temperatura de la sala)" : "presión y temperatura de la sala (aire y muestra)",
                       std::hypot(uP, uT) / sq3, how + "; c_aire = " + num(c, 3) + " (" + o.air_coupling_note + ")"});
    if (o.sealed) {
        // Celda cerrada: la muestra está a su propia presión; con sensor se corrige a 1 atm.
        const double dPs = (o.sample_sensor ? o.sample_sensor_hPa : std::max(o.sample_gauge_hPa, 1.0)) * 100.0;
        char k[64];
        std::snprintf(k, sizeof k, "%.2f·10⁻⁵", dnsdP * 1e5 * 1e5);
        b.items.push_back({"presión de la muestra en la celda cerrada", dnsdP * dPs / sq3,
                           (o.sample_sensor ? "medida y corregida a 1 atm: sensor ±" + num(o.sample_sensor_hPa, 1) + " hPa"
                                            : "sin medir: sobrepresión de " + num(o.sample_gauge_hPa, 0) + " hPa") +
                               "; dn/dP = " + k + " por bar (κ = " + num(kap * 1e10, 2) + "·10⁻¹⁰ /Pa)"});
    }
}

}  // namespace ortmk
