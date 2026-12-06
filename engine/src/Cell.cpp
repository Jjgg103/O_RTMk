#include "ortmk/Cell.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>

#include "ortmk/Optics.hpp"
#include "ortmk/Pressure.hpp"
#include "ortmk/Sample.hpp"
#include "ortmk/Thermal.hpp"

namespace ortmk {

namespace {
constexpr double kSigmaSB = 5.670374419e-8;

CellPid pidFrom(const json::Value* v, CellPid p) {
    if (!v) return p;
    p.setpoint = v->get("consigna_C", p.setpoint);
    p.kp = v->get("kp", p.kp);
    p.ki = v->get("ki", p.ki);
    p.kd = v->get("kd", p.kd);
    p.out_min = v->get("min", p.out_min);
    p.out_max = v->get("max", p.out_max);
    return p;
}

CellProbe probeFrom(const json::Value* v, CellProbe p) {
    if (!v) return p;
    p.r = v->get("r_mm", p.r);
    p.z = v->get("z_mm", p.z);
    p.noise_mK = v->get("ruido_mK", p.noise_mK);
    p.tau_s = v->get("tau_s", p.tau_s);
    p.accuracy_C = v->get("exactitud_C", p.accuracy_C);
    p.model = v->getString("modelo", p.model);
    return p;
}

// PID con anti-saturación por integración condicional.
struct Pid {
    CellPid p;
    double integ = 0, prev = 0;
    bool first = true;
    bool saturated = false;
    double step(double reading, double dt) {
        const double e = p.setpoint - reading;
        const double d = first ? 0.0 : (e - prev) / dt;
        first = false;
        prev = e;
        const double u = p.kp * e + p.ki * (integ + e * dt) + p.kd * d;
        const double out = std::clamp(u, p.out_min, p.out_max);
        saturated = out != u;
        if (!saturated || (u > out && e < 0) || (u < out && e > 0)) integ += e * dt;
        return out;
    }
};
}  // namespace

double liquidExpansion(const std::string& spec) {
    constexpr double kWater = 2.07e-4;  // agua a 20 °C
    const SamplePtr s = makeSample(spec);
    if (const auto* su = dynamic_cast<const SucroseSample*>(s.get())) return kWater + 4.0e-6 * su->brix();
    if (const auto* t = dynamic_cast<const TabulatedSample*>(s.get())) {
        const auto& e = t->entry();
        const double w = std::clamp(e.w_offset + e.w_per_c * t->concentration(), 0.0, 1.0);
        double a = 3.0e-4;
        if (e.thermal == "etanol") a = 1.09e-3;
        else if (e.thermal == "glicerina") a = 5.0e-4;
        else if (e.thermal == "aceite") a = 7.0e-4;
        else if (e.thermal == "miel") a = 4.8e-4;
        else if (e.key != "glucosa") a = 4.0e-4;  // sales
        return (1 - w) * kWater + w * a;
    }
    return kWater;
}

CellConfig CellConfig::fromJson(const json::Value& v) {
    CellConfig c;
    c.name = v.getString("nombre", c.name);
    if (const auto* m = v.find("malla")) {
        c.dr_mm = m->get("dr_mm", c.dr_mm);
        c.dz_mm = m->get("dz_mm", c.dz_mm);
    }
    c.h_ext = v.get("h_exterior_W_m2K", c.h_ext);
    if (const auto* rs = v.find("regiones"))
        for (const auto& r : rs->items()) {
            CellRegion g;
            g.role = r.getString("rol", "");
            g.material = r.getString("material", "");
            const auto& rr = r.at("r_mm").items();
            const auto& zz = r.at("z_mm").items();
            g.r0 = rr.at(0).asNumber();
            g.r1 = rr.at(1).asNumber();
            g.z0 = zz.at(0).asNumber();
            g.z1 = zz.at(1).asNumber();
            g.emissivity_gap = r.get("emisividad_hueco", 0.0);
            if (g.role.empty() || (g.material.empty() && g.role != "muestra"))
                throw std::runtime_error("celda: cada región necesita «rol» y «material»");
            if (!(g.r1 > g.r0 && g.z1 > g.z0)) throw std::runtime_error("celda: región «" + g.role + "» vacía");
            c.regions.push_back(g);
        }
    if (const auto* rc = v.find("resistencias_contacto_m2K_W"))
        for (const auto& [k, x] : rc->members()) c.contact[k] = x.asNumber();
    if (const auto* l = v.find("laser")) {
        c.laser_max_W = l->get("potencia_max_W", c.laser_max_W);
        c.laser_absorptance = l->get("absorcion", c.laser_absorptance);
        c.laser_beams = l->getInt("haces", c.laser_beams);
        c.laser_wavelength_nm = l->get("longitud_onda_nm", c.laser_wavelength_nm);
        c.laser_efficiency = l->get("eficiencia", c.laser_efficiency);
        c.laser_pid = pidFrom(l->find("pid"), c.laser_pid);
        c.laser_pid.out_min = 0;
        c.laser_pid.out_max = c.laser_max_W;
    }
    if (const auto* p = v.find("peltier")) {
        c.tec_imax_A = p->get("imax_A", c.tec_imax_A);
        c.tec_vmax_V = p->get("vmax_V", c.tec_vmax_V);
        c.tec_dtmax_K = p->get("dtmax_K", c.tec_dtmax_K);
        c.tec_th_K = p->get("th_K", c.tec_th_K);
        c.tec_v_limit_V = p->get("v_limite_V", c.tec_vmax_V);
        c.tec_r_driver_ohm = p->get("r_driver_ohm", c.tec_r_driver_ohm);
        c.sink_C_J_K = p->get("disipador_C_J_K", c.sink_C_J_K);
        c.sink_R_K_W = p->get("disipador_R_K_W", c.sink_R_K_W);
        c.peltier_offset_K = p->get("desfase_K", c.peltier_offset_K);
        c.peltier_pid = pidFrom(p->find("pid"), c.peltier_pid);
    }
    c.probe_in = probeFrom(v.find("termistor_interior"), c.probe_in);
    c.probe_out = probeFrom(v.find("termistor_exterior"), c.probe_out);
    if (const auto* p = v.find("presion")) {
        c.membrane_compliance_m3_Pa = p->get("membrana_m3_Pa", c.membrane_compliance_m3_Pa);
        c.fill_pressure_hPa = p->get("presion_llenado_hPa", c.fill_pressure_hPa);
        c.static_sensor_accuracy_hPa = p->get("sensor_exactitud_hPa", c.static_sensor_accuracy_hPa);
        c.static_sensor_noise_hPa = p->get("sensor_ruido_hPa", c.static_sensor_noise_hPa);
        c.static_sensor_model = p->getString("sensor_modelo", c.static_sensor_model);
        c.piezo_tau_s = p->get("piezo_tau_s", c.piezo_tau_s);
        c.piezo_mV_per_hPa = p->get("piezo_mV_hPa", c.piezo_mV_per_hPa);
        c.piezo_noise_mV = p->get("piezo_ruido_mV", c.piezo_noise_mV);
        c.piezo_threshold_mV = p->get("piezo_umbral_mV", c.piezo_threshold_mV);
        c.piezo_model = p->getString("piezo_modelo", c.piezo_model);
    }
    if (const auto* e = v.find("serpentin")) {
        c.coil_ntu = e->get("NTU", c.coil_ntu);
        c.fill_time_s = e->get("llenado_s", c.fill_time_s);
    }
    if (const auto* e = v.find("electronica")) {
        c.electronics_W = e->get("potencia_W", c.electronics_W);
        c.air_rise_K_W = e->get("calentamiento_aire_K_W", c.air_rise_K_W);
        c.supply_V = e->get("tension_V", c.supply_V);
    }
    c.peltier_pid.setpoint = c.laser_pid.setpoint - c.peltier_offset_K;
    if (c.regions.empty()) throw std::runtime_error("celda: no hay regiones");
    return c;
}

CellScenario CellScenario::fromJson(const json::Value& v) {
    CellScenario s;
    s.T_ambient = v.get("T_ambiente_C", s.T_ambient);
    s.T_sample0 = v.get("T_muestra_C", s.T_sample0);
    if (const auto* t = v.find("T_inicial_C"); t && t->isNumber()) s.T_initial = t->asNumber();
    s.sample = v.getString("muestra", s.sample);
    s.duration_s = v.get("duracion_s", s.duration_s);
    s.dt_s = v.get("paso_s", s.dt_s);
    s.t_close_s = v.get("cierre_valvulas_s", s.t_close_s);
    s.target_brix = v.get("objetivo_brix", s.target_brix);
    s.snapshots = v.getInt("instantaneas", s.snapshots);
    s.seed = static_cast<unsigned>(v.getInt("semilla", static_cast<int>(s.seed)));
    if (const auto* ev = v.find("eventos"))
        for (const auto& e : ev->items())
            s.events.push_back({e.get("t_s", 0.0), e.getString("tipo", "golpe"), e.get("amplitud_hPa", 0.0), e.get("anchura_s", 0.05)});
    return s;
}

CellResult simulateCell(const CellConfig& cfg, const CellScenario& sc) {
    CellResult R;
    R.sample = sc.sample;
    const SamplePtr sample = makeSample(sc.sample);
    // ---- malla ----
    double rmax = 0, zmin = 1e300, zmax = -1e300;
    for (const auto& g : cfg.regions) {
        rmax = std::max(rmax, g.r1);
        zmin = std::min(zmin, g.z0);
        zmax = std::max(zmax, g.z1);
    }
    const double dr = cfg.dr_mm, dz = cfg.dz_mm;
    const int nr = static_cast<int>(std::ceil(rmax / dr - 1e-9)), nz = static_cast<int>(std::ceil((zmax - zmin) / dz - 1e-9));
    const int N = nr * nz;
    R.nr = nr;
    R.nz = nz;
    R.dr = dr;
    R.dz = dz;
    std::vector<int> region(N, -1);
    for (int j = 0; j < nz; ++j)
        for (int i = 0; i < nr; ++i) {
            const double r = (i + 0.5) * dr, z = zmin + (j + 0.5) * dz;
            for (int k = static_cast<int>(cfg.regions.size()) - 1; k >= 0; --k) {
                const auto& g = cfg.regions[k];
                if (r >= g.r0 && r < g.r1 && z >= g.z0 && z < g.z1) {
                    region[j * nr + i] = k;
                    break;
                }
            }
        }
    // Roles y materiales.
    std::map<std::string, int> roleIdx;
    for (const auto& g : cfg.regions)
        if (!roleIdx.count(g.role)) {
            roleIdx[g.role] = static_cast<int>(R.roles.size());
            R.roles.push_back(g.role);
        }
    R.cell_role.assign(N, -1);
    std::vector<double> kc(N, 0), C(N, 0), Vol(N, 0);
    const double Tref = 293.15;
    const double m = 1e-3;  // mm → m
    for (int c = 0; c < N; ++c) {
        if (region[c] < 0) continue;
        const auto& g = cfg.regions[region[c]];
        R.cell_role[c] = roleIdx[g.role];
        const ThermalMaterial mat = thermalMaterial(g.role == "muestra" ? sc.sample : g.material);
        double k = mat.k;
        if (g.emissivity_gap > 0) k += 4 * kSigmaSB * g.emissivity_gap * Tref * Tref * Tref * (g.r1 - g.r0) * m;  // radiación en el hueco
        const int i = c % nr;
        const double r0 = i * dr * m, r1 = (i + 1) * dr * m;
        Vol[c] = kPi * (r1 * r1 - r0 * r0) * dz * m;
        kc[c] = k;
        C[c] = mat.rho * mat.c * Vol[c];
        R.volume_cm3[g.role] += Vol[c] * 1e6;
    }
    const auto roleOf = [&](int c) -> const std::string& {
        static const std::string air = "aire";
        return R.cell_role[c] < 0 ? air : R.roles[R.cell_role[c]];
    };
    const auto contactR = [&](const std::string& a, const std::string& b) {
        if (a == b) return 0.0;
        auto it = cfg.contact.find(a + "|" + b);
        if (it != cfg.contact.end()) return it->second;
        it = cfg.contact.find(b + "|" + a);
        if (it != cfg.contact.end()) return it->second;
        return 0.0;
    };
    // Conductancias: vecino +r (índice 0) y +z (índice 1) de cada celda; y la exterior.
    std::vector<double> Gr(N, 0), Gz(N, 0), Gext(N, 0);
    for (int j = 0; j < nz; ++j)
        for (int i = 0; i < nr; ++i) {
            const int c = j * nr + i;
            if (R.cell_role[c] < 0) continue;
            const double rf = (i + 1) * dr * m;
            const double Ar = 2 * kPi * rf * dz * m;
            const double r0 = i * dr * m;
            const double Az = kPi * (rf * rf - r0 * r0);
            // +r
            if (i + 1 < nr && R.cell_role[c + 1] >= 0) {
                const int o = c + 1;
                Gr[c] = Ar / (0.5 * dr * m / kc[c] + 0.5 * dr * m / kc[o] + contactR(roleOf(c), roleOf(o)));
            } else {
                Gext[c] += cfg.h_ext * Ar;
            }
            // −r: si el vecino es aire (no el eje)
            if (i > 0 && R.cell_role[c - 1] < 0) Gext[c] += cfg.h_ext * 2 * kPi * r0 * dz * m;
            // +z
            if (j + 1 < nz && R.cell_role[c + nr] >= 0) {
                const int o = c + nr;
                Gz[c] = Az / (0.5 * dz * m / kc[c] + 0.5 * dz * m / kc[o] + contactR(roleOf(c), roleOf(o)));
            } else {
                Gext[c] += cfg.h_ext * Az;
            }
            if (j == 0 || R.cell_role[c - nr] < 0) Gext[c] += cfg.h_ext * Az;
        }
    // Conjuntos de celdas.
    std::vector<int> sampleCells, absorberCells, outerCells, coldCells, prismCells, gasCells, contactCells;
    for (int c = 0; c < N; ++c) {
        const std::string& r = roleOf(c);
        if (r == "muestra") sampleCells.push_back(c);
        else if (r == "absorbedor") absorberCells.push_back(c);
        else if (r == "frio") coldCells.push_back(c);
        else if (r == "prisma") prismCells.push_back(c);
        else if (r == "gas") gasCells.push_back(c);
        if (r == "exterior" || r == "frio") outerCells.push_back(c);
        if (r == "muestra" && c >= nr && roleOf(c - nr) == "prisma") contactCells.push_back(c);
    }
    if (sampleCells.empty()) throw std::runtime_error("celda: no hay región «muestra»");
    if (absorberCells.empty()) throw std::runtime_error("celda: no hay región «absorbedor» para el láser");
    if (coldCells.empty()) throw std::runtime_error("celda: no hay región «frio» para la Peltier");
    if (contactCells.empty()) throw std::runtime_error("celda: la muestra no toca el prisma (región «prisma» debajo)");
    const auto probeCell = [&](const CellProbe& p, const char* what) {
        const int i = std::clamp(static_cast<int>(p.r / dr), 0, nr - 1), j = std::clamp(static_cast<int>((p.z - zmin) / dz), 0, nz - 1);
        const int c = j * nr + i;
        if (R.cell_role[c] < 0) throw std::runtime_error(std::string("celda: el ") + what + " está en el aire");
        return c;
    };
    const int pin = probeCell(cfg.probe_in, "termistor interior"), pout = probeCell(cfg.probe_out, "termistor exterior");
    const auto mean = [&](const std::vector<int>& cells, const std::vector<double>& T) {
        double a = 0, w = 0;
        for (int c : cells) {
            a += C[c] * T[c];
            w += C[c];
        }
        return w > 0 ? a / w : std::numeric_limits<double>::quiet_NaN();
    };
    const auto sumC = [&](const std::vector<int>& cells) {
        double w = 0;
        for (int c : cells) w += C[c];
        return w;
    };
    // ---- condiciones iniciales ----
    const double Tset = cfg.laser_pid.setpoint;
    const double T0 = std::isfinite(sc.T_initial) ? sc.T_initial : Tset;
    std::vector<double> T(N, T0);
    for (int c : outerCells) T[c] = Tset - cfg.peltier_offset_K;
    for (int c : gasCells) T[c] = Tset - 0.5 * cfg.peltier_offset_K;
    for (int c = 0; c < N; ++c)
        if (roleOf(c) == "aislante" || roleOf(c) == "carcasa") T[c] = 0.5 * (Tset + sc.T_ambient);
    // La muestra llega por el serpentín (si lo hay), que le pasa casi toda la diferencia al exterior.
    const double Text0 = Tset - cfg.peltier_offset_K;
    const double Tin = cfg.coil_ntu > 0 ? Text0 + (sc.T_sample0 - Text0) * std::exp(-cfg.coil_ntu) : sc.T_sample0;
    R.T_sample_in_C = Tin;
    for (int c : sampleCells) T[c] = Tin;
    const double coilJ = sumC(sampleCells) * (Tin - sc.T_sample0);  // calor que el serpentín le quita al exterior
    double Tsink = sc.T_ambient + 2.0;
    double readIn = T[pin], readOut = T[pout];
    double probeIn = T[pin], probeOut = T[pout];

    // ---- Peltier: parámetros del módulo ----
    const double S = cfg.tec_vmax_V / cfg.tec_th_K;
    const double Rm = cfg.tec_vmax_V * (cfg.tec_th_K - cfg.tec_dtmax_K) / (cfg.tec_imax_A * cfg.tec_th_K);
    const double Tcm = cfg.tec_th_K - cfg.tec_dtmax_K;
    const double Ktec = S * S * Tcm * Tcm / (2 * Rm * cfg.tec_dtmax_K);  // conducción pasiva entre caras (W/K)

    // ---- presión ----
    const double V = R.volume_cm3["muestra"] * 1e-6;  // m³
    R.sample_volume_uL = V * 1e9;
    R.alpha_l = liquidExpansion(sc.sample);
    R.kappa_l = liquidCompressibility(*sample);
    const double compliance = R.kappa_l * V + cfg.membrane_compliance_m3_Pa;
    const double dPdT = R.alpha_l * V / compliance;  // Pa/K
    // Índice: dn/dT y dn/dP de la muestra.
    const double n20 = sample->index(kSodiumD_um, 20.0).real();
    R.dn_dT = (sample->index(kSodiumD_um, 20.05).real() - sample->index(kSodiumD_um, 19.95).real()) / 0.1;
    const double dndP = indexPressureCoefficient(n20, R.kappa_l);
    R.dn_dP_per_bar = dndP * 1e5;
    const double bx = std::clamp(std::isfinite(brixFromIndex20(n20)) ? brixFromIndex20(n20) : 20.0, 0.5, 84.0);
    const double dndB = (sucroseIndex20(bx + 0.5) - sucroseIndex20(bx - 0.5));

    // ---- matriz (constante) ----
    const double dt = sc.dt_s;
    std::vector<double> diag(N, 1.0);
    for (int c = 0; c < N; ++c) {
        if (R.cell_role[c] < 0) continue;
        double d = C[c] / dt + Gext[c] + Gr[c] + Gz[c];
        if (c % nr > 0) d += Gr[c - 1];
        if (c >= nr) d += Gz[c - nr];
        diag[c] = d;
    }
    const auto apply = [&](const std::vector<double>& x, std::vector<double>& y) {
        for (int c = 0; c < N; ++c) {
            if (R.cell_role[c] < 0) {
                y[c] = x[c];
                continue;
            }
            double v = diag[c] * x[c];
            if (Gr[c] > 0) v -= Gr[c] * x[c + 1];
            if (c % nr > 0 && Gr[c - 1] > 0) v -= Gr[c - 1] * x[c - 1];
            if (Gz[c] > 0) v -= Gz[c] * x[c + nr];
            if (c >= nr && Gz[c - nr] > 0) v -= Gz[c - nr] * x[c - nr];
            y[c] = v;
        }
    };
    std::vector<double> rhs(N), rr(N), zz(N), pp(N), Ap(N), src(N);
    const auto solve = [&](std::vector<double>& x) {
        apply(x, Ap);
        double bn = 0;
        for (int c = 0; c < N; ++c) {
            rr[c] = rhs[c] - Ap[c];
            zz[c] = rr[c] / diag[c];
            pp[c] = zz[c];
            bn += rhs[c] * rhs[c];
        }
        double rz = 0;
        for (int c = 0; c < N; ++c) rz += rr[c] * zz[c];
        const double tol2 = 1e-26 * std::max(bn, 1e-30);
        for (int it = 0; it < 4000; ++it) {
            double r2 = 0;
            for (int c = 0; c < N; ++c) r2 += rr[c] * rr[c];
            if (r2 <= tol2) break;
            apply(pp, Ap);
            double pAp = 0;
            for (int c = 0; c < N; ++c) pAp += pp[c] * Ap[c];
            const double a = rz / pAp;
            for (int c = 0; c < N; ++c) {
                x[c] += a * pp[c];
                rr[c] -= a * Ap[c];
                zz[c] = rr[c] / diag[c];
            }
            double rz2 = 0;
            for (int c = 0; c < N; ++c) rz2 += rr[c] * zz[c];
            const double b = rz2 / rz;
            rz = rz2;
            for (int c = 0; c < N; ++c) pp[c] = zz[c] + b * pp[c];
        }
    };

    // ---- bucle temporal ----
    std::mt19937_64 rng(sc.seed);
    std::normal_distribution<double> gauss(0.0, 1.0);
    Pid lpid{cfg.laser_pid}, ppid{cfg.peltier_pid};
    const double Cabs = sumC(absorberCells), Ccold = sumC(coldCells), Couter = sumC(outerCells);
    double laserW = 0, Qplate = 0, Ipel = 0, elecPel = 0, driverLoss = 0;
    bool closed = false;
    double Tclose = 0, Pstatic = 101325.0, Pprev = 101325.0, piezoY = 0;
    const int steps = static_cast<int>(std::ceil(sc.duration_s / dt));
    const int snapEvery = std::max(1, steps / std::max(1, sc.snapshots - 1));
    double Tair = sc.T_ambient;
    int lastN = 0, lastLsat = 0, lastPsat = 0;
    double sGrad = 0, sCont = 0, sCont2 = 0, sPrism = 0, sLaser = 0, sPel = 0, sP = 0, sP2 = 0, sDrv = 0;
    const int k0 = static_cast<int>(0.8 * steps);
    std::vector<double> lastPiezoPeak;
    double lastDetect = -1e9;
    for (int k = 0; k <= steps; ++k) {
        const double t = k * dt;
        // Sondas: retardo de primer orden + ruido.
        probeIn += (T[pin] - probeIn) * (1 - std::exp(-dt / cfg.probe_in.tau_s));
        probeOut += (T[pout] - probeOut) * (1 - std::exp(-dt / cfg.probe_out.tau_s));
        readIn = probeIn + 1e-3 * cfg.probe_in.noise_mK * gauss(rng);
        readOut = probeOut + 1e-3 * cfg.probe_out.noise_mK * gauss(rng);
        // Control.
        laserW = lpid.step(readIn, dt);
        Qplate = ppid.step(readOut, dt);
        {
            const double Tp = mean(coldCells, T) + 273.15, Ts = Tsink + 273.15;
            const bool cooling = Qplate < 0;
            const double Th = cooling ? Ts : Tp, Tc = cooling ? Tp : Ts;
            const double Q = std::fabs(Qplate);
            double I;
            bool sat = false;
            if (cooling) {
                const double disc = S * S * Tc * Tc - 2 * Rm * Q;
                I = disc >= 0 ? (S * Tc - std::sqrt(disc)) / Rm : S * Tc / Rm;
                sat = disc < 0;
            } else {
                I = (-S * Th + std::sqrt(S * S * Th * Th + 2 * Rm * Q)) / Rm;
            }
            const double Imax = std::min(cfg.tec_imax_A, std::max(0.0, (cfg.tec_v_limit_V - S * std::fabs(Th - Tc)) / Rm));
            if (I > Imax) {
                I = Imax;
                sat = true;
            }
            const double Qc = S * I * Tc - 0.5 * I * I * Rm, Qh = S * I * Th + 0.5 * I * I * Rm;
            Qplate = cooling ? -Qc : Qh;
            const double qSink = cooling ? Qh : -Qc;
            Ipel = I;
            elecPel = Qh - Qc;
            driverLoss = I * I * cfg.tec_r_driver_ohm;
            ppid.saturated = ppid.saturated || sat;
            // Disipador pasivo (explícito) con la conducción pasiva del módulo.
            const double qK = Ktec * (Ts - Tp);  // del disipador a la placa
            Tsink += dt / cfg.sink_C_J_K * (qSink - qK - (Tsink - Tair) / cfg.sink_R_K_W);
            std::fill(src.begin(), src.end(), 0.0);
            for (int c : coldCells) src[c] += (Qplate + qK) * C[c] / Ccold;
        }
        for (int c : absorberCells) src[c] += cfg.laser_absorptance * laserW * C[c] / Cabs;
        if (Couter > 0) {
            for (int c : outerCells) src[c] += (1 - cfg.laser_absorptance) * laserW * C[c] / Couter;
            if (t < cfg.fill_time_s && cfg.coil_ntu > 0)
                for (int c : outerCells) src[c] -= coilJ / cfg.fill_time_s * C[c] / Couter;
        }
        // Aire alrededor: la electrónica, el láser y la Peltier calientan la caja.
        const double totalW = cfg.electronics_W + laserW / std::max(0.05, cfg.laser_efficiency) + elecPel + driverLoss;
        Tair += (sc.T_ambient + cfg.air_rise_K_W * totalW - Tair) * (1 - std::exp(-dt / 120.0));

        // Presión (con sub-pasos de 1 ms para los piezoeléctricos).
        const double Tsm = mean(sampleCells, T);
        if (!closed && t >= sc.t_close_s) {
            closed = true;
            Tclose = Tsm;
        }
        const double Pthermal = closed ? cfg.fill_pressure_hPa * 100 + dPdT * (Tsm - Tclose) : cfg.fill_pressure_hPa * 100;
        const int sub = std::max(1, static_cast<int>(std::lround(dt / 1e-3)));
        double peak = 0;
        const double a = cfg.piezo_tau_s / (cfg.piezo_tau_s + dt / sub);
        for (int q = 0; q < sub; ++q) {
            const double tq = t + (q + 1) * dt / sub;
            const double Pq = Pstatic + (Pthermal - Pstatic) * (q + 1) / sub;
            double pulse = 0;
            for (const auto& e : sc.events) {
                const double x = (tq - e.t) / std::max(1e-3, e.width_s);
                if (std::fabs(x) < 6) pulse += e.amplitude_hPa * 100 * std::exp(-0.5 * x * x);
            }
            const double Ptot = Pq + pulse;
            piezoY = a * (piezoY + Ptot - Pprev);
            Pprev = Ptot;
            const double mv = piezoY / 100 * cfg.piezo_mV_per_hPa + cfg.piezo_noise_mV * gauss(rng);
            if (std::fabs(mv) > std::fabs(peak)) peak = mv;
        }
        Pstatic = Pthermal;
        if (std::fabs(peak) > cfg.piezo_threshold_mV && t - lastDetect > 0.5) {
            lastDetect = t;
            std::string what = "sin evento declarado (ruido o cambio térmico)";
            double best = 1e300;
            for (const auto& e : sc.events)
                if (std::fabs(e.t - t) < best && std::fabs(e.t - t) < 1.0) {
                    best = std::fabs(e.t - t);
                    what = e.kind;
                }
            R.piezo_detections.push_back({t, what});
        }
        const double Pread = Pstatic + 100 * cfg.static_sensor_noise_hPa * gauss(rng);

        // Registro.
        const double Tc = mean(contactCells, T);
        const double errN = R.dn_dT * (Tc - readIn) + dndP * (Pstatic - Pread);
        R.t.push_back(t);
        R.T_probe_in.push_back(T[pin]);
        R.T_probe_out.push_back(T[pout]);
        R.T_read_in.push_back(readIn);
        R.T_read_out.push_back(readOut);
        R.T_contact.push_back(Tc);
        R.T_sample_mean.push_back(Tsm);
        R.T_prism.push_back(prismCells.empty() ? Tc : mean(prismCells, T));
        R.T_gas.push_back(gasCells.empty() ? 0.0 : mean(gasCells, T));
        R.T_outer.push_back(mean(outerCells, T));
        R.T_sink.push_back(Tsink);
        R.T_air.push_back(Tair);
        R.laser_W.push_back(laserW);
        R.peltier_W.push_back(Qplate);
        R.peltier_I_A.push_back(Ipel);
        R.peltier_elec_W.push_back(elecPel);
        R.P_hPa.push_back(Pstatic / 100);
        R.P_read_hPa.push_back(Pread / 100);
        R.piezo_mV.push_back(peak);
        R.error_n.push_back(errN);
        R.error_brix.push_back(errN / dndB);
        if (k >= k0) {
            ++lastN;
            sGrad += Tc - T[pin];
            sCont += Tc;
            sCont2 += Tc * Tc;
            sPrism += R.T_prism.back() - T[pin];
            sLaser += laserW;
            sPel += elecPel;
            sDrv += driverLoss;
            sP += Pstatic / 100;
            sP2 += (Pstatic / 100) * (Pstatic / 100);
            if (lpid.saturated) ++lastLsat;
            if (ppid.saturated) ++lastPsat;
        }
        if (k % snapEvery == 0 || k == steps) {
            R.snapshot_t.push_back(t);
            std::vector<float> f(N);
            for (int c = 0; c < N; ++c) f[c] = R.cell_role[c] < 0 ? std::numeric_limits<float>::quiet_NaN() : static_cast<float>(T[c]);
            R.snapshots.push_back(std::move(f));
        }
        if (k == steps) break;
        // Paso implícito.
        for (int c = 0; c < N; ++c) rhs[c] = R.cell_role[c] < 0 ? T[c] : C[c] / dt * T[c] + Gext[c] * Tair + src[c];
        solve(T);
    }
    // Resumen.
    const double n = std::max(1, lastN);
    R.gradient_mean_C = sGrad / n;
    R.contact_std_mK = 1e3 * std::sqrt(std::max(0.0, sCont2 / n - (sCont / n) * (sCont / n)));
    R.prism_offset_C = sPrism / n;
    R.laser_mean_W = sLaser / n;
    R.peltier_elec_mean_W = sPel / n;
    R.sink_T_C = Tsink;
    R.total_W = cfg.electronics_W + R.laser_mean_W / std::max(0.05, cfg.laser_efficiency) + R.peltier_elec_mean_W + sDrv / n;
    R.P_mean_hPa = sP / n;
    R.P_std_hPa = std::sqrt(std::max(0.0, sP2 / n - (sP / n) * (sP / n)));
    // Conductancia efectiva interior → exterior: lo que pone el láser para mantener la diferencia.
    {
        const double dT = (R.T_probe_in.empty() ? 0 : R.T_probe_in.back()) - (R.T_outer.empty() ? 0 : R.T_outer.back());
        R.G_gas_W_K = std::fabs(dT) > 1e-3 ? cfg.laser_absorptance * R.laser_mean_W / dT : 0.0;
    }
    R.laser_saturated_frac = lastLsat / n;
    R.peltier_saturated_frac = lastPsat / n;
    R.laser_saturated = R.laser_saturated_frac > 0.05;
    R.error_final_brix = R.error_brix.empty() ? 0 : R.error_brix.back();
    for (int k = static_cast<int>(R.error_brix.size()) - 1; k >= 0; --k)
        if (std::fabs(R.error_brix[k]) >= sc.target_brix) {
            R.t_ready_s = k + 1 < static_cast<int>(R.t.size()) ? R.t[k + 1] : -1;
            break;
        } else if (k == 0) {
            R.t_ready_s = 0;
        }
    return R;
}

json::Value CellResult::toJson(bool snaps) const {
    using json::Value;
    Value v = Value::object();
    v["muestra"] = sample;
    Value& g = v["malla"];
    g["nr"] = nr;
    g["nz"] = nz;
    g["dr_mm"] = dr;
    g["dz_mm"] = dz;
    g["roles"] = Value::array(roles);
    g["rol_celda"] = Value::array(cell_role);
    Value& vol = v["volumen_cm3"];
    for (const auto& [k, x] : volume_cm3) vol[k] = x;
    v["t_s"] = Value::array(t);
    Value& s = v["series"];
    s["T_termistor_interior"] = Value::array(T_probe_in);
    s["T_termistor_exterior"] = Value::array(T_probe_out);
    s["T_lectura_interior"] = Value::array(T_read_in);
    s["T_lectura_exterior"] = Value::array(T_read_out);
    s["T_contacto"] = Value::array(T_contact);
    s["T_muestra_media"] = Value::array(T_sample_mean);
    s["T_prisma"] = Value::array(T_prism);
    s["T_gas"] = Value::array(T_gas);
    s["T_exterior"] = Value::array(T_outer);
    s["T_disipador"] = Value::array(T_sink);
    s["T_aire"] = Value::array(T_air);
    s["laser_W"] = Value::array(laser_W);
    s["peltier_W"] = Value::array(peltier_W);
    s["peltier_I_A"] = Value::array(peltier_I_A);
    s["peltier_electrica_W"] = Value::array(peltier_elec_W);
    s["P_hPa"] = Value::array(P_hPa);
    s["P_lectura_hPa"] = Value::array(P_read_hPa);
    s["piezo_mV"] = Value::array(piezo_mV);
    s["error_n"] = Value::array(error_n);
    s["error_brix"] = Value::array(error_brix);
    Value det = Value::array();
    for (const auto& [tt, w] : piezo_detections) {
        Value e = Value::object();
        e["t_s"] = tt;
        e["evento"] = w;
        det.push(e);
    }
    v["piezo_detecciones"] = det;
    Value& r = v["resumen"];
    r["gradiente_contacto_termistor_C"] = gradient_mean_C;
    r["estabilidad_contacto_mK"] = contact_std_mK;
    r["desfase_prisma_C"] = prism_offset_C;
    r["laser_medio_W"] = laser_mean_W;
    r["laser_saturado_frac"] = laser_saturated_frac;
    r["peltier_electrica_media_W"] = peltier_elec_mean_W;
    r["peltier_saturada_frac"] = peltier_saturated_frac;
    r["disipador_C"] = sink_T_C;
    r["consumo_total_W"] = total_W;
    r["presion_media_hPa"] = P_mean_hPa;
    r["presion_std_hPa"] = P_std_hPa;
    r["dn_dT"] = dn_dT;
    r["dn_dP_por_bar"] = dn_dP_per_bar;
    r["t_lista_s"] = t_ready_s;
    r["error_final_brix"] = error_final_brix;
    r["G_gas_W_K"] = G_gas_W_K;
    r["volumen_muestra_uL"] = sample_volume_uL;
    r["dilatacion_1_K"] = alpha_l;
    r["compresibilidad_1_Pa"] = kappa_l;
    r["T_muestra_entrada_C"] = T_sample_in_C;
    if (snaps) {
        v["instantaneas_t_s"] = Value::array(snapshot_t);
        Value a = Value::array();
        for (const auto& f : snapshots) {
            Value row = Value::array();
            for (float x : f) row.push(std::isfinite(x) ? Value(std::round(x * 1e4) / 1e4) : Value());
            a.push(row);
        }
        v["instantaneas"] = a;
    }
    return v;
}

}  // namespace ortmk
