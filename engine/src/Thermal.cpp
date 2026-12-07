#include "ortmk/Thermal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>
#include <stdexcept>

#include "ortmk/LaserOptics.hpp"
#include "ortmk/Optics.hpp"
#include "ortmk/Sample.hpp"

namespace ortmk {

namespace {
constexpr double kSigma = 5.670374419e-8;  // Stefan–Boltzmann
constexpr double kLv = 2.45e6;             // calor latente de vaporización del agua (J/kg, ~20 °C)
constexpr double kRhoAir = 1.20, kCpAir = 1005.0, kLewis = 0.85;
constexpr double kRv = 461.5;              // J/(kg·K), vapor de agua
constexpr double kHLid = 2.0;              // h bajo una tapa (aire confinado)

double round3(double x) { return std::round(x * 1000.0) / 1000.0; }

int rolePriority(const std::string& r) {
    if (r == "termometro") return 0;
    if (r == "muestra") return 1;
    if (r == "base") return 2;
    if (r == "prisma") return 3;
    return 4;
}
}  // namespace

double saturationPressure(double T_C) { return 611.2 * std::exp(17.62 * T_C / (243.12 + T_C)); }

const std::vector<ThermalMaterial>& thermalCatalog() {
    // Valores típicos a 20–25 °C (k en W/m·K, ρ en kg/m³, c en J/kg·K, emisividad).
    static const std::vector<ThermalMaterial> c = {
        {"N-BK7", 1.114, 2510, 858, 0.92},
        {"silice_fundida", 1.38, 2203, 740, 0.92},
        {"agua", 0.598, 998, 4182, 0.95},
        {"aluminio", 167, 2700, 896, 0.09},
        {"aluminio_anodizado", 167, 2700, 896, 0.80},
        {"cobre", 398, 8960, 385, 0.05},
        {"laton", 109, 8530, 380, 0.10},
        {"acero_inox", 16.2, 8000, 500, 0.30},
        {"acrilico", 0.19, 1190, 1470, 0.90},
        {"PLA", 0.13, 1240, 1800, 0.90},
        {"madera_MDF", 0.12, 750, 1700, 0.90},
        // Módulo Peltier visto como un bloque: placas de alúmina + pastillas de Bi₂Te₃ con huecos de aire
        // (conductancia pasiva de un módulo de 20×20×3,6 mm ≈ 0,1–0,15 W/K).
        {"peltier_modulo", 1.2, 4000, 500, 0.90},
        {"N-SF11", 0.95, 3220, 431, 0.92},  // Schott N-SF11 (al final: el índice 2 es el agua)
        // Celda del M3 ultra: gases del hueco, aislante y plásticos técnicos (20 °C, 1 atm).
        {"nitrogeno", 0.0259, 1.165, 1040, 0.0},
        {"helio", 0.155, 0.166, 5193, 0.0},
        {"argon", 0.0177, 1.661, 520, 0.0},
        {"aire_seco", 0.0257, 1.204, 1005, 0.0},
        {"espuma_PU", 0.025, 35, 1400, 0.90},
        {"aerogel", 0.015, 150, 1000, 0.90},
        {"PEEK", 0.25, 1300, 1320, 0.90},
        {"zafiro", 35.0, 3980, 761, 0.90},
        {"cobre_dorado", 390, 8960, 385, 0.03},
        {"FR4", 0.3, 1850, 1100, 0.90},
    };
    return c;
}

ThermalMaterial thermalMaterial(const std::string& name) {
    for (const auto& m : thermalCatalog())
        if (m.name == name) return m;
    if (name.rfind("sacarosa", 0) == 0 || name.rfind("brix", 0) == 0) {
        // Disolución de sacarosa: correlaciones aproximadas en función de B (% en masa).
        const auto colon = name.find(':');
        const double B = colon == std::string::npos ? 0.0 : std::stod(name.substr(colon + 1));
        ThermalMaterial m{name, 0.598 * (1 - 0.0055 * B), 998 * (1 + 0.00386 * B + 1.27e-5 * B * B), 4182 * (1 - 0.0063 * B), 0.95};
        return m;
    }
    if (name == "agua" || name.rfind("n:", 0) == 0 || name == "muestra") {
        ThermalMaterial m = thermalCatalog()[2];
        m.name = name;
        return m;
    }
    // Muestras del catálogo: propiedades del agua mezcladas con las del soluto por fracción en masa.
    for (const auto& e : sampleCatalog()) {
        if (name.rfind(e.key, 0) != 0) continue;
        const auto colon = name.find(':');
        const double c = e.quantity.empty() ? 0.0 : (colon == std::string::npos ? e.c_default : std::stod(name.substr(colon + 1)));
        const double w = std::clamp(e.w_offset + e.w_per_c * c, 0.0, 1.0);
        struct P { double k, rho, c; };
        const P water{0.598, 998, 4182};
        P sol = water;
        if (e.thermal == "etanol") sol = {0.167, 789, 2440};
        else if (e.thermal == "glicerina") sol = {0.285, 1261, 2430};
        else if (e.thermal == "miel") sol = {0.40, 1590, 1250};       // azúcares de la miel (miel al 18 %: k ≈ 0,5, c ≈ 2,4 kJ/kgK)
        else if (e.thermal == "aceite") sol = {0.17, 915, 1970};
        else if (e.key == "glucosa") sol = {0.33, 1540, 1250};
        else sol = {0.60, 2160, 870};                                    // sales
        const double rho = 1.0 / ((1 - w) / water.rho + w / sol.rho);
        return ThermalMaterial{name, (1 - w) * water.k + w * sol.k, rho, (1 - w) * water.c + w * sol.c, 0.95};
    }
    std::string known;
    for (const auto& m : thermalCatalog()) known += (known.empty() ? "" : ", ") + m.name;
    throw std::runtime_error("material térmico desconocido «" + name + "» (" + known + ", agua, sacarosa:<°Bx>)");
}

// ---- escenario ---------------------------------------------------------------------------
double ThermalScenario::contactResistance(const std::string& a, const std::string& b) const {
    auto it = contact_resistance.find(a + "|" + b);
    if (it != contact_resistance.end()) return it->second;
    it = contact_resistance.find(b + "|" + a);
    if (it != contact_resistance.end()) return it->second;
    // Por defecto: contacto seco entre sólidos; los líquidos mojan (sin resistencia).
    if (a == "muestra" || b == "muestra") return 0.0;
    return 1.0e-3;
}

ThermalScenario ThermalScenario::fromJson(const json::Value& v) {
    ThermalScenario s;
    s.T_ambient = v.get("T_ambiente_C", s.T_ambient);
    s.relative_humidity = v.get("humedad_relativa", s.relative_humidity);
    s.h_conv = v.get("h_conveccion_W_m2K", s.h_conv);
    s.duration_s = v.get("duracion_s", s.duration_s);
    s.dt_s = v.get("paso_s", s.dt_s);
    s.dx_mm = v.get("malla_mm", s.dx_mm);
    s.snapshots = v.getInt("instantaneas", s.snapshots);
    s.sample = v.getString("muestra", s.sample);
    if (const auto* t = v.find("T_muestra_C"); t && t->isNumber()) s.T_sample0 = t->asNumber();
    for (const char* key : {"T_inicial_C", "T_iniciales_C"})
        if (const auto* ti = v.find(key))
            for (const auto& [k, x] : ti->members()) s.T_initial[k] = x.asNumber();
    s.lid = v.getBool("tapa", s.lid);
    s.evaporation = v.getBool("evaporacion", s.evaporation);
    s.radiation = v.getBool("radiacion", s.radiation);
    s.laser_absorptance = v.get("absorcion_laser_muestra", s.laser_absorptance);
    if (const auto* rc = v.find("resistencias_contacto_m2K_W"))
        for (const auto& [k, x] : rc->members()) s.contact_resistance[k] = x.asNumber();
    if (const auto* mo = v.find("materiales"))
        for (const auto& [k, x] : mo->members()) s.material_override[k] = x.asString();
    if (const auto* fs = v.find("fuentes"))
        for (const auto& f : fs->items()) {
            HeatSource h;
            h.type = f.getString("tipo", h.type);
            h.role = f.getString("rol", "");
            h.value = f.get("valor", 0.0);
            h.t_on = f.get("desde_s", 0.0);
            h.t_off = f.get("hasta_s", h.t_off);
            h.label = f.getString("etiqueta", h.type);
            if (const auto* r = f.find("region"); r && r->isArray() && r->items().size() == 4) {
                h.has_region = true;
                h.x0 = std::min(r->items()[0].asNumber(), r->items()[2].asNumber());
                h.x1 = std::max(r->items()[0].asNumber(), r->items()[2].asNumber());
                h.z0 = std::min(r->items()[1].asNumber(), r->items()[3].asNumber());
                h.z1 = std::max(r->items()[1].asNumber(), r->items()[3].asNumber());
            }
            if (h.type != "temperatura" && h.type != "potencia" && h.type != "flujo" && h.type != "disipador")
                throw std::runtime_error("fuente de calor: tipo desconocido «" + h.type + "» (temperatura, potencia, flujo, disipador)");
            if (h.type == "disipador" && !(h.value > 0)) throw std::runtime_error("fuente «disipador»: la resistencia térmica debe ser > 0 K/W");
            s.sources.push_back(h);
        }
    if (const auto* mj = v.find("mejillas"))
        for (const auto& [k, x] : mj->members()) s.clamps[k] = x.asString();
    s.clamp_contact_m2K_W = v.get("contacto_mejillas_m2K_W", s.clamp_contact_m2K_W);
    s.clamp_area_mm2 = v.get("area_mejillas_mm2", s.clamp_area_mm2);
    s.clamp_emissivity = v.get("emisividad_mejillas", s.clamp_emissivity);
    s.bridges_3d = v.getBool("puentes_3d", s.bridges_3d);
    s.anchors = v.getBool("anclajes", s.anchors);
    s.control = v.getBool("control", s.control);
    s.control_from_s = v.get("control_desde_s", s.control_from_s);
    if (const auto* el = v.find("electronica"))
        for (const auto& e : el->items()) s.electronics.emplace_back(e.getString("nombre", "?"), e.get("W", 0.0));
    s.air_rise_K_W = v.get("calentamiento_aire_K_W", s.air_rise_K_W);
    s.other_consumption_W = v.get("otro_consumo_W", s.other_consumption_W);
    s.air_tau_s = v.get("retardo_aire_s", s.air_tau_s);
    s.supply_V = v.get("tension_fuente_V", s.supply_V);
    s.thermometer_location = v.getString("termometro_en", s.thermometer_location);
    s.thermometer_offset_C = v.get("sesgo_termometro_C", s.thermometer_offset_C);
    if (!(s.dt_s > 0) || !(s.duration_s > 0) || !(s.dx_mm > 0)) throw std::runtime_error("escenario: paso, duración y malla deben ser > 0");
    return s;
}

json::Value ThermalScenario::toJson() const {
    json::Value v = json::Value::object();
    v["T_ambiente_C"] = T_ambient;
    v["humedad_relativa"] = relative_humidity;
    v["h_conveccion_W_m2K"] = h_conv;
    v["duracion_s"] = duration_s;
    v["paso_s"] = dt_s;
    v["malla_mm"] = dx_mm;
    v["instantaneas"] = snapshots;
    v["muestra"] = sample;
    v["T_muestra_C"] = std::isfinite(T_sample0) ? json::Value(T_sample0) : json::Value();
    v["tapa"] = lid;
    v["evaporacion"] = evaporation;
    v["radiacion"] = radiation;
    v["absorcion_laser_muestra"] = laser_absorptance;
    if (!T_initial.empty()) {
        json::Value ti = json::Value::object();
        for (const auto& [k, x] : T_initial) ti[k] = x;
        v["T_iniciales_C"] = ti;
    }
    json::Value rc = json::Value::object();
    for (const auto& [k, x] : contact_resistance) rc[k] = x;
    v["resistencias_contacto_m2K_W"] = rc;
    json::Value mo = json::Value::object();
    for (const auto& [k, x] : material_override) mo[k] = x;
    v["materiales"] = mo;
    json::Value fs = json::Value::array();
    for (const auto& h : sources) {
        json::Value f = json::Value::object();
        f["tipo"] = h.type;
        f["rol"] = h.role;
        f["valor"] = h.value;
        f["desde_s"] = h.t_on;
        f["hasta_s"] = std::isfinite(h.t_off) ? json::Value(h.t_off) : json::Value();
        f["etiqueta"] = h.label;
        if (h.has_region) f["region"] = json::Value::array(std::vector<double>{h.x0, h.z0, h.x1, h.z1});
        fs.push(f);
    }
    v["fuentes"] = fs;
    if (!clamps.empty()) {
        json::Value& mj = v["mejillas"];
        for (const auto& [k, x] : clamps) mj[k] = x;
        v["contacto_mejillas_m2K_W"] = clamp_contact_m2K_W;
        v["area_mejillas_mm2"] = clamp_area_mm2;
        v["emisividad_mejillas"] = clamp_emissivity;
    }
    v["puentes_3d"] = bridges_3d;
    v["anclajes"] = anchors;
    v["control"] = control;
    v["control_desde_s"] = control_from_s;
    if (!electronics.empty()) {
        json::Value el = json::Value::array();
        for (const auto& [n, w] : electronics) {
            json::Value e = json::Value::object();
            e["nombre"] = n;
            e["W"] = w;
            el.push(e);
        }
        v["electronica"] = el;
    }
    v["calentamiento_aire_K_W"] = air_rise_K_W;
    v["otro_consumo_W"] = other_consumption_W;
    v["retardo_aire_s"] = air_tau_s;
    v["tension_fuente_V"] = supply_V;
    v["termometro_en"] = thermometer_location;
    v["sesgo_termometro_C"] = thermometer_offset_C;
    return v;
}

// ---- simulación --------------------------------------------------------------------------------
ThermalResult simulateThermal(const Design& d, const ThermalScenario& sc) {
    ThermalResult R;
    R.scenario = sc;
    R.sample = sc.sample;
    const SamplePtr sample = makeSample(sc.sample);
    // Aire alrededor de la óptica: ambiente + calentamiento por la electrónica (ya en régimen al empezar,
    // porque la electrónica se enciende antes de poner la muestra). Las pérdidas del driver se añaden en
    // cada paso con el retardo del aire.
    double Pstatic = 0;
    for (const auto& e : sc.electronics) Pstatic += e.second;
    R.electronics_W = Pstatic;
    double Ta = sc.T_ambient + sc.air_rise_K_W * Pstatic;

    // Piezas y materiales.
    std::vector<const DesignPart*> parts;
    for (const auto& p : d.parts) parts.push_back(&p);
    for (const auto* p : parts) {
        ThermalPartInfo info;
        info.name = p->name;
        info.role = p->role;
        info.material = p->role == "muestra" ? sc.sample : p->material;
        if (auto it = sc.material_override.find(p->role); it != sc.material_override.end()) info.material = it->second;
        info.props = thermalMaterial(info.material);
        info.depth_mm = p->depth_mm;
        info.T0 = Ta;
        if (p->role == "muestra" && std::isfinite(sc.T_sample0)) info.T0 = sc.T_sample0;
        if (auto it = sc.T_initial.find(p->role); it != sc.T_initial.end()) info.T0 = it->second;
        R.parts.push_back(info);
    }
    const int P = static_cast<int>(parts.size());

    // Malla.
    double xmin = 1e300, xmax = -1e300, zmin = 1e300, zmax = -1e300;
    for (const auto* p : parts)
        for (const auto& poly : p->polygons)
            for (const auto& q : poly) {
                xmin = std::min(xmin, q.x);
                xmax = std::max(xmax, q.x);
                zmin = std::min(zmin, q.y);
                zmax = std::max(zmax, q.y);
            }
    const double h = sc.dx_mm;
    R.dx = h;
    R.x0 = xmin - h;
    R.z0 = zmin - h;
    R.nx = static_cast<int>(std::ceil((xmax - xmin) / h)) + 2;
    R.nz = static_cast<int>(std::ceil((zmax - zmin) / h)) + 2;
    if (static_cast<long>(R.nx) * R.nz > 400000) throw std::runtime_error("térmico: malla demasiado fina (aumente malla_mm)");
    const int nx = R.nx, nz = R.nz, N = nx * nz;
    R.cell_part.assign(N, -1);
    std::vector<int> order(P);
    for (int i = 0; i < P; ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return rolePriority(parts[a]->role) < rolePriority(parts[b]->role); });
    for (int j = 0; j < nz; ++j)
        for (int i = 0; i < nx; ++i) {
            const Vec2 c{R.x0 + (i + 0.5) * h, R.z0 + (j + 0.5) * h};
            for (int k : order)
                if (parts[k]->contains(c)) {
                    R.cell_part[j * nx + i] = k;
                    break;
                }
        }

    const double hm = h * 1e-3;  // m
    std::vector<double> C(N, 0.0), T(N, Ta), Tinit(N, Ta);
    for (int c = 0; c < N; ++c) {
        const int p = R.cell_part[c];
        if (p < 0) continue;
        const auto& m = R.parts[p].props;
        C[c] = m.rho * m.c * hm * hm * (R.parts[p].depth_mm * 1e-3);
        T[c] = Tinit[c] = R.parts[p].T0;
    }
    for (int p = 0; p < P; ++p) {
        auto& info = R.parts[p];
        int count = 0;
        for (int c = 0; c < N; ++c) count += (R.cell_part[c] == p);
        info.area_mm2 = count * h * h;
        info.volume_cm3 = info.area_mm2 * info.depth_mm * 1e-3;
        info.mass_g = info.volume_cm3 * info.props.rho * 1e-3;
        info.heat_capacity_J_K = info.mass_g * 1e-3 * info.props.c;
    }

    // Conductancias.
    const double TaK = Ta + 273.15;
    std::vector<double> GE(N, 0.0), GN(N, 0.0), Gconv(N, 0.0), Grad(N, 0.0), Aevap(N, 0.0);
    const auto depthOf = [&](int c) { return R.parts[R.cell_part[c]].depth_mm * 1e-3; };
    const auto hrad = [&](int c) {
        return sc.radiation ? 4.0 * R.parts[R.cell_part[c]].props.emissivity * kSigma * TaK * TaK * TaK : 0.0;
    };
    const auto pair = [&](int a, int b) {
        const auto& pa = R.parts[R.cell_part[a]];
        const auto& pb = R.parts[R.cell_part[b]];
        const double A = hm * std::min(pa.depth_mm, pb.depth_mm) * 1e-3;
        const double Rc = (R.cell_part[a] == R.cell_part[b]) ? 0.0 : sc.contactResistance(pa.role, pb.role);
        return A / (hm / (2 * pa.props.k) + hm / (2 * pb.props.k) + Rc);
    };
    for (int j = 0; j < nz; ++j)
        for (int i = 0; i < nx; ++i) {
            const int c = j * nx + i;
            if (R.cell_part[c] < 0) continue;
            const bool isSample = parts[R.cell_part[c]]->role == "muestra";
            const double hconv = isSample && sc.lid ? kHLid : sc.h_conv;
            const double A = hm * depthOf(c);
            const int nb[4] = {i + 1 < nx ? c + 1 : -1, i > 0 ? c - 1 : -1, j + 1 < nz ? c + nx : -1, j > 0 ? c - nx : -1};
            for (int k = 0; k < 4; ++k) {
                const int o = nb[k];
                if (o >= 0 && R.cell_part[o] >= 0) {
                    if (k == 0) GE[c] = pair(c, o);
                    if (k == 2) GN[c] = pair(c, o);
                } else {
                    Gconv[c] += hconv * A;
                    Grad[c] += hrad(c) * A;
                    if (k == 2 && isSample && sc.evaporation && !sc.lid) Aevap[c] += A;
                }
            }
            if (!isSample && !sc.clamps.count(parts[R.cell_part[c]]->role)) {  // caras en ±y (aletas)
                Gconv[c] += sc.h_conv * 2 * hm * hm;
                Grad[c] += hrad(c) * 2 * hm * hm;
            }
        }

    // Anclajes (panel, tacos, soportes): cada contacto reparte su área entre las celdas de la pieza tocada que
    // caen en su huella xz. Conductancia por celda: A / (R contacto + espesor/2 del anclaje / k + resistencia
    // superficie–media de la pieza: profundidad/(3k) por una cara ±y, medio lado de celda si no). Una cara ±y
    // tapada por el anclaje deja de perder calor al aire como aleta.
    struct AnchorRun {
        std::vector<int> cells;
        std::vector<double> G;
        double C = 0, Gair = 0, T = 0, Gsum = 0;
    };
    std::vector<AnchorRun> anchorRun;
    if (sc.anchors)
        for (const auto& an : d.anchors) {
            const ThermalMaterial am = thermalMaterial(an.material);
            AnchorRun ar;
            ThermalResult::AnchorInfo info;
            info.name = an.name;
            info.role = an.role;
            info.material = an.material;
            for (const auto& ct : an.contacts) {
                // Margen: medio lado de celda en una cara ±y; uno entero si el contacto es una línea del borde
                // de la sección (cara ±x o ±z), para alcanzar la fila de celdas que la toca.
                const double mg = ct.face_y ? 0.5 * h : h;
                std::vector<int> cells;
                for (int c = 0; c < N; ++c) {
                    if (R.cell_part[c] < 0 || parts[R.cell_part[c]]->role != ct.role) continue;
                    const double x = R.x0 + ((c % nx) + 0.5) * h, z = R.z0 + ((c / nx) + 0.5) * h;
                    if (x >= ct.x0 - mg && x <= ct.x1 + mg && z >= ct.z0 - mg && z <= ct.z1 + mg) cells.push_back(c);
                }
                if (cells.empty() || !(ct.area_mm2 > 0)) continue;
                info.touches.push_back(ct.role);
                const double Acell = ct.area_mm2 * 1e-6 / cells.size();
                const double Rc = sc.contactResistance(an.role, ct.role);
                for (int c : cells) {
                    const auto& pi = R.parts[R.cell_part[c]];
                    const double Rbody = ct.face_y ? pi.depth_mm * 1e-3 / (3 * pi.props.k) : 0.5 * hm / pi.props.k;
                    const double G = Acell / (Rc + 0.5 * an.thickness_mm * 1e-3 / am.k + Rbody);
                    ar.cells.push_back(c);
                    ar.G.push_back(G);
                    ar.Gsum += G;
                    const bool fins = parts[R.cell_part[c]]->role != "muestra" && !sc.clamps.count(parts[R.cell_part[c]]->role);
                    if (ct.face_y && fins) {
                        const double Arm = std::min(Acell, hm * hm);
                        Gconv[c] = std::max(0.0, Gconv[c] - sc.h_conv * Arm);
                        Grad[c] = std::max(0.0, Grad[c] - hrad(c) * Arm);
                    }
                }
            }
            if (ar.cells.empty()) continue;
            ar.C = am.rho * am.c * an.volume_mm3 * 1e-9;
            const double hr = sc.radiation ? 4 * am.emissivity * kSigma * TaK * TaK * TaK : 0.0;
            ar.Gair = (sc.h_conv + hr) * an.air_area_mm2 * 1e-6;
            // Parte del estado estacionario con las temperaturas iniciales de las piezas que toca.
            double num = ar.Gair * Ta;
            for (std::size_t k = 0; k < ar.cells.size(); ++k) num += ar.G[k] * T[ar.cells[k]];
            ar.T = num / (ar.Gair + ar.Gsum);
            info.mass_g = am.rho * an.volume_mm3 * 1e-6;
            info.heat_capacity_J_K = ar.C;
            info.G_contact_W_K = ar.Gsum;
            info.G_air_W_K = ar.Gair;
            info.T0 = info.T_last = ar.T;
            R.anchors.push_back(info);
            anchorRun.push_back(std::move(ar));
        }

    // Óptica: zona iluminada y potencia del láser que entra en la muestra.
    int samplePart = -1, prismPart = -1;
    for (int p = 0; p < P; ++p) {
        if (parts[p]->role == "muestra") samplePart = p;
        if (parts[p]->role == "prisma") prismPart = p;
    }
    double zoneX0 = -1e300, zoneX1 = 1e300;
    try {
        const LaserRefractometer lr(d);
        const LaserResult lres = lr.simulate(*sample, Ta, Ta, 2001, 0);
        if (lres.hit_x_max > lres.hit_x_min) {
            zoneX0 = lres.hit_x_min;
            zoneX1 = lres.hit_x_max;
        }
        R.laser_W_into_sample = d.laser.power_mW * 1e-3 * lres.power_into_sample;
    } catch (const std::exception&) {
    }
    // Celdas de contacto (muestra sobre el prisma) dentro de la zona iluminada.
    std::vector<int> contact, contactAll;
    for (int j = 1; j < nz; ++j)
        for (int i = 0; i < nx; ++i) {
            const int c = j * nx + i;
            if (R.cell_part[c] == samplePart && R.cell_part[c - nx] == prismPart) {
                contactAll.push_back(c);
                const double x = R.x0 + (i + 0.5) * h;
                if (x >= zoneX0 && x <= zoneX1) contact.push_back(c);
            }
        }
    if (contact.empty()) contact = contactAll;
    R.contact_zone_x0 = std::isfinite(zoneX0) && zoneX0 > -1e299 ? zoneX0 : 0;
    R.contact_zone_x1 = std::isfinite(zoneX1) && zoneX1 < 1e299 ? zoneX1 : 0;
    const double laserHeat = R.laser_W_into_sample * sc.laser_absorptance;

    // Celda del termómetro.
    std::vector<int> probe;
    if (sc.thermometer_location == "muestra" || !d.thermometer.present) {
        for (int c = 0; c < N; ++c)
            if (R.cell_part[c] == samplePart) probe.push_back(c);
    } else {
        // Punta de la sonda (y alrededores dentro de 0,8 mm, todo de la misma pieza).
        const Vec2 tip = d.thermometer.tip;
        const int ti = std::clamp(static_cast<int>((tip.x - R.x0) / h), 0, nx - 1);
        const int tj = std::clamp(static_cast<int>((tip.y - R.z0) / h), 0, nz - 1);
        int best = -1;
        double bd = 1e300;
        for (int j = std::max(0, tj - 6); j <= std::min(nz - 1, tj + 6); ++j)
            for (int i = std::max(0, ti - 6); i <= std::min(nx - 1, ti + 6); ++i) {
                const int c = j * nx + i;
                if (R.cell_part[c] < 0) continue;
                const double dxp = R.x0 + (i + 0.5) * h - tip.x, dzp = R.z0 + (j + 0.5) * h - tip.y;
                const double dist = dxp * dxp + dzp * dzp;
                if (dist < bd) {
                    bd = dist;
                    best = c;
                }
            }
        if (best >= 0) probe.push_back(best);
    }
    if (probe.empty()) throw std::runtime_error("térmico: no se encontró la posición del termómetro");

    // Fuentes: celdas afectadas.
    struct ActiveSource {
        const HeatSource* src;
        std::vector<int> cells;
        std::vector<double> area;  // para flujo: área expuesta de cada celda (m²)
    };
    std::vector<ActiveSource> srcs;
    for (const auto& s : sc.sources) {
        ActiveSource a{&s, {}, {}};
        for (int j = 0; j < nz; ++j)
            for (int i = 0; i < nx; ++i) {
                const int c = j * nx + i;
                if (R.cell_part[c] < 0) continue;
                if (!s.role.empty() && parts[R.cell_part[c]]->role != s.role) continue;
                const double x = R.x0 + (i + 0.5) * h, z = R.z0 + (j + 0.5) * h;
                if (s.has_region && (x < s.x0 || x > s.x1 || z < s.z0 || z > s.z1)) continue;
                if (s.type == "flujo") {
                    double A = 0;
                    const int nb[4] = {i + 1 < nx ? c + 1 : -1, i > 0 ? c - 1 : -1, j + 1 < nz ? c + nx : -1, j > 0 ? c - nx : -1};
                    for (int o : nb)
                        if (o < 0 || R.cell_part[o] < 0) A += hm * depthOf(c);
                    if (A <= 0) continue;
                    a.area.push_back(A);
                }
                a.cells.push_back(c);
            }
        if (a.cells.empty()) throw std::runtime_error("fuente «" + s.label + "»: no afecta a ninguna celda");
        srcs.push_back(std::move(a));
    }

    // Actuador del control. Resistencia: la potencia se reparte por toda la pieza. Peltier: el calor P
    // entra (o sale) por la cara que toca la placa y −P + P_eléctrica por la que toca el disipador; la
    // conducción pasiva entre caras la pone el propio material del módulo.
    std::vector<int> ctrlCells, sinkCells;
    const bool useControl = d.control.present && sc.control;
    const bool peltier = d.control.actuator == "peltier";
    if (useControl) {
        const auto touches = [&](int c, const std::string& role) {
            const int i = c % nx, j = c / nx;
            const int nb[4] = {i + 1 < nx ? c + 1 : -1, i > 0 ? c - 1 : -1, j + 1 < nz ? c + nx : -1, j > 0 ? c - nx : -1};
            for (int o : nb)
                if (o >= 0 && R.cell_part[o] >= 0 && parts[R.cell_part[o]]->role == role) return true;
            return false;
        };
        for (int c = 0; c < N; ++c) {
            if (R.cell_part[c] < 0 || parts[R.cell_part[c]]->role != d.control.role) continue;
            if (!peltier || touches(c, d.control.plate_role)) ctrlCells.push_back(c);
            if (peltier && touches(c, d.control.sink_role)) sinkCells.push_back(c);
        }
        if (ctrlCells.empty())
            throw std::runtime_error("control: la pieza «" + d.control.role + "» no existe o no toca la placa («" + d.control.plate_role + "»)");
        if (peltier && sinkCells.empty())
            throw std::runtime_error("control: la Peltier no toca el disipador («" + d.control.sink_role + "»)");
    }
    double ctrlCtot = 0, sinkCtot = 0;
    for (int c : ctrlCells) ctrlCtot += C[c];
    for (int c : sinkCells) sinkCtot += C[c];
    double integ = 0, prevErr = 0, ctrlP = 0, ctrlElec = 0, ctrlI = 0, driverLoss = 0, sinkW = 0;
    double lastElec = 0, lastPumped = 0, lastDriver = 0, lastSink = 0;
    int lastN = 0, lastSat = 0;
    bool ctrlSat = false;
    bool firstCtrl = true;

    // Mejillas: conductancia de cada celda abrazada con la pieza a la que van unidas (pasta + medio
    // espesor del vidrio: para una lámina calentada por las dos caras, la resistencia superficie–media es d/(6k)).
    struct Clamp {
        std::vector<int> cells, refCells;
        std::vector<double> G;
        double Gair = 0;  // pérdida al aire de las mejillas (W/K)
    };
    std::vector<Clamp> clampSet;
    for (const auto& [held, ref] : sc.clamps) {
        Clamp cl;
        int heldPart = -1;
        for (int c = 0; c < N; ++c) {
            if (R.cell_part[c] < 0) continue;
            const std::string& rr = parts[R.cell_part[c]]->role;
            if (rr == held) {
                heldPart = R.cell_part[c];
                const auto& pi = R.parts[R.cell_part[c]];
                const double hEff = 1.0 / (sc.clamp_contact_m2K_W + pi.depth_mm * 1e-3 / (6 * pi.props.k));
                cl.cells.push_back(c);
                cl.G.push_back(hEff * 2 * hm * hm);
            } else if (rr == ref) {
                cl.refCells.push_back(c);
            }
        }
        if (cl.cells.empty() || cl.refCells.empty())
            throw std::runtime_error("mejillas: faltan piezas con rol «" + held + "» o «" + ref + "»");
        const double area = (sc.clamp_area_mm2 > 0 ? sc.clamp_area_mm2 : 4 * R.parts[heldPart].area_mm2) * 1e-6;
        const double hr = 4 * kSigma * sc.clamp_emissivity * std::pow(TaK, 3);
        cl.Gair = (sc.h_conv + hr) * area;
        clampSet.push_back(std::move(cl));
    }

    // Puentes 3D entre regiones separadas de una misma pieza.
    struct Bridge {
        std::vector<int> a, b;
        double G = 0;
    };
    std::vector<Bridge> bridges;
    if (sc.bridges_3d)
        for (int p = 0; p < P; ++p) {
            const auto& polys = parts[p]->polygons;
            if (polys.size() < 2) continue;
            std::vector<std::vector<int>> reg(polys.size());
            for (int c = 0; c < N; ++c) {
                if (R.cell_part[c] != p) continue;
                const Vec2 q{R.x0 + ((c % nx) + 0.5) * h, R.z0 + ((c / nx) + 0.5) * h};
                for (std::size_t r = 0; r < polys.size(); ++r)
                    if (pointInPolygon(polys[r], q)) {
                        reg[r].push_back(c);
                        break;
                    }
            }
            const auto bbox = [](const Polygon& poly) {
                double x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
                for (const auto& v : poly) {
                    x0 = std::min(x0, v.x);
                    x1 = std::max(x1, v.x);
                    z0 = std::min(z0, v.y);
                    z1 = std::max(z1, v.y);
                }
                return std::array<double, 4>{x0, x1, z0, z1};
            };
            const double Y = parts[p]->extent_y_mm;
            for (std::size_t r = 0; r < polys.size(); ++r)
                for (std::size_t t = r + 1; t < polys.size(); ++t) {
                    if (reg[r].empty() || reg[t].empty()) continue;
                    const auto A = bbox(polys[r]), B = bbox(polys[t]);
                    const double hz = std::min(A[3], B[3]) - std::max(A[2], B[2]);
                    const double g = std::max(A[0], B[0]) - std::min(A[1], B[1]);
                    if (!(hz > 0) || !(g > 0) || !(Y > g)) continue;
                    Bridge br{reg[r], reg[t], R.parts[p].props.k * (hz * 1e-3) * ((Y - g) * 1e-3) / (kPi * 0.5 * g * 1e-3)};
                    bridges.push_back(std::move(br));
                }
        }

    // Pares de piezas en contacto (para los flujos).
    std::map<std::pair<int, int>, int> flowIndex;
    for (int c = 0; c < N; ++c) {
        if (R.cell_part[c] < 0) continue;
        for (int o : {c + 1, c + nx}) {
            if (o >= N || (o == c + 1 && (c % nx) == nx - 1) || R.cell_part[o] < 0 || R.cell_part[o] == R.cell_part[c]) continue;
            const int a = std::min(R.cell_part[c], R.cell_part[o]), b = std::max(R.cell_part[c], R.cell_part[o]);
            if (!flowIndex.count({a, b})) {
                flowIndex[{a, b}] = static_cast<int>(R.flows.size());
                R.flows.push_back({a, b, {}});
            }
        }
    }

    // Actividad del agua (sacarosa: Raoult) para la evaporación.
    double aw = 1.0;
    if (const auto* ss = dynamic_cast<const SucroseSample*>(sample.get())) {
        const double B = ss->brix();
        const double xw = (100 - B) / 18.015 / ((100 - B) / 18.015 + B / 342.3);
        aw = xw;
    }
    const double hmass = sc.h_conv / (kRhoAir * kCpAir * std::pow(kLewis, 2.0 / 3.0));  // m/s
    // Humedad absoluta del aire de la habitación (calentarlo no le añade vapor).
    const double rhoVapAir = sc.relative_humidity * saturationPressure(sc.T_ambient) / (kRv * (sc.T_ambient + 273.15));
    const auto evapFlux = [&](double Ts) {  // W/m²
        const double rhoVapS = aw * saturationPressure(Ts) / (kRv * (Ts + 273.15));
        return std::max(0.0, hmass * (rhoVapS - rhoVapAir) * kLv);
    };

    // Series.
    R.part_mean_T.assign(P, {});
    R.part_stored_J.assign(P, {});
    R.part_conv_W.assign(P, {});
    R.part_rad_W.assign(P, {});
    R.part_evap_W.assign(P, {});
    R.part_source_W.assign(P, {});
    const int steps = static_cast<int>(std::ceil(sc.duration_s / sc.dt_s));
    const int every = std::max(1, steps / 400);
    const int snapEvery = std::max(1, steps / std::max(1, sc.snapshots - 1));
    double reading = 0;
    for (int c : probe) reading += T[c];
    reading /= probe.size();
    const double tau = d.thermometer.present ? d.thermometer.tau_s : 5.0;
    const double resT = d.thermometer.present ? d.thermometer.resolution_C : 0.1;
    double cumulativeIn = 0;  // ∫(fuentes − pérdidas) dt
    double E0 = 0;
    for (int c = 0; c < N; ++c) E0 += C[c] * T[c];

    R.nD20_true = sample->index(kSodiumD_um, kReferenceT_C).real();
    R.brix_true = brixFromIndex20(R.nD20_true);

    std::vector<double> diag(N), b(N), x(N), evapW(N, 0.0), srcW(N, 0.0);
    std::vector<char> fixed(N, 0), factoredFixed;
    std::vector<double> Lb, y(N, 0.0);
    bool factored = false;
    std::vector<double> Gnb(4 * static_cast<std::size_t>(N), 0.0);
    std::vector<double> fixedT(N, 0.0);

    const auto record = [&](double t, const std::vector<double>& Tc, const std::vector<double>& evap, const std::vector<double>& src,
                            const std::vector<double>& fixedInjection, double balance) {
        R.t.push_back(t);
        std::vector<double> sumT(P, 0), cnt(P, 0), stored(P, 0), conv(P, 0), rad(P, 0), ev(P, 0), so(P, 0);
        for (int c = 0; c < N; ++c) {
            const int q = R.cell_part[c];
            if (q < 0) continue;
            sumT[q] += Tc[c];
            cnt[q] += 1;
            stored[q] += C[c] * (Tc[c] - Tinit[c]);
            conv[q] += Gconv[c] * (Tc[c] - Ta);
            rad[q] += Grad[c] * (Tc[c] - Ta);
            ev[q] += evap[c];
            so[q] += src[c] + fixedInjection[c];
        }
        for (int q = 0; q < P; ++q) {
            R.part_mean_T[q].push_back(round3(cnt[q] ? sumT[q] / cnt[q] : Ta));
            R.part_stored_J[q].push_back(stored[q]);
            R.part_conv_W[q].push_back(conv[q]);
            R.part_rad_W[q].push_back(rad[q]);
            R.part_evap_W[q].push_back(ev[q]);
            R.part_source_W[q].push_back(so[q]);
        }
        for (auto& f : R.flows) f.W.push_back(0.0);
        for (int c = 0; c < N; ++c) {
            if (R.cell_part[c] < 0) continue;
            for (int o : {c + 1, c + nx}) {
                if (o >= N || (o == c + 1 && (c % nx) == nx - 1) || R.cell_part[o] < 0 || R.cell_part[o] == R.cell_part[c]) continue;
                const double G = (o == c + 1) ? GE[c] : GN[c];
                const int a = R.cell_part[c], bb = R.cell_part[o];
                const double q = G * (Tc[c] - Tc[o]);  // de c hacia o
                auto& f = R.flows[flowIndex[{std::min(a, bb), std::max(a, bb)}]];
                f.W.back() += (a < bb) ? q : -q;
            }
        }
        double tc = 0;
        for (int c : contact) tc += Tc[c];
        tc /= contact.size();
        double tp = 0;
        for (int c : probe) tp += Tc[c];
        tp /= probe.size();
        R.T_contact.push_back(round3(tc));
        R.T_probe.push_back(round3(tp));
        const double shown = std::round(reading / resT) * resT + sc.thermometer_offset_C;
        R.T_reading.push_back(round3(shown));
        R.balance_J.push_back(balance);
        const double nD = sample->index(kSodiumD_um, tc).real();
        const double n20 = nD - (waterIndex(kSodiumD_um, shown) - waterIndex(kSodiumD_um, kReferenceT_C));
        R.nD_true.push_back(nD);
        R.nD20_est.push_back(n20);
        R.brix_est.push_back(brixFromIndex20(n20));
    };

    std::vector<double> zeroN(N, 0.0);
    record(0.0, T, zeroN, zeroN, zeroN, 0.0);
    if (useControl) {
        R.control_W.push_back(0.0);
        R.control_elec_W.push_back(0.0);
    }
    R.snapshot_t.push_back(0.0);
    R.snapshots.emplace_back(T.begin(), T.end());

    for (int step = 1; step <= steps; ++step) {
        const double t = step * sc.dt_s, dt = sc.dt_s;
        // Fuentes activas.
        std::fill(srcW.begin(), srcW.end(), 0.0);
        std::fill(fixed.begin(), fixed.end(), 0);
        sinkW = 0;
        for (const auto& a : srcs) {
            const auto& s = *a.src;
            if (t <= s.t_on || t > s.t_off) continue;
            if (s.type == "temperatura") {
                for (int c : a.cells) {
                    fixed[c] = 1;
                    fixedT[c] = s.value;
                }
            } else if (s.type == "disipador") {
                double Ctot = 0, Tm = 0;
                for (int c : a.cells) {
                    Ctot += C[c];
                    Tm += C[c] * T[c];
                }
                const double q = (Tm / Ctot - Ta) / s.value;  // W que se llevan las aletas al aire
                sinkW += q;
                for (int c : a.cells) srcW[c] -= q * C[c] / Ctot;
            } else if (s.type == "potencia") {
                double Ctot = 0;
                for (int c : a.cells) Ctot += C[c];
                for (int c : a.cells) srcW[c] += s.value * C[c] / Ctot;  // reparto por volumen
            } else {
                for (std::size_t k = 0; k < a.cells.size(); ++k) srcW[a.cells[k]] += s.value * a.area[k];
            }
        }
        if (useControl) {
            ctrlP = 0;
            if (t > sc.control_from_s) {
                // PID sobre la lectura del termómetro (con su retardo), integral con anti-saturación.
                const double err = d.control.setpoint_C - reading;
                const double deriv = firstCtrl ? 0.0 : (err - prevErr) / dt;
                firstCtrl = false;
                prevErr = err;
                const double unsat = d.control.kp * err + d.control.ki * (integ + err * dt) + d.control.kd * deriv;
                ctrlP = std::clamp(unsat, d.control.p_min_W, d.control.p_max_W);
                if (unsat == ctrlP || (unsat > ctrlP && err < 0) || (unsat < ctrlP && err > 0)) integ += err * dt;
            }
            ctrlI = 0;
            ctrlSat = false;
            if (peltier && d.control.tec_imax_A > 0) {
                // Modelo físico del módulo: la cara que recibe el calor bombeado está a Th y la otra a Tc.
                // Qc = S·I·Tc − ½·I²·R (calor que se saca de la cara fría), Qh = S·I·Th + ½·I²·R,
                // P = Qh − Qc = S·I·(Th − Tc) + I²·R. La conducción entre caras la hace la malla.
                double Tp = 0, Ts = 0;
                for (int c : ctrlCells) Tp += C[c] * T[c];
                for (int c : sinkCells) Ts += C[c] * T[c];
                Tp = Tp / ctrlCtot + 273.15;
                Ts = Ts / sinkCtot + 273.15;
                const auto& cs = d.control;
                const double S = cs.tec_vmax_V / cs.tec_th_K;
                const double Rm = cs.tec_vmax_V * (cs.tec_th_K - cs.tec_dtmax_K) / (cs.tec_imax_A * cs.tec_th_K);
                const double Vlim = cs.v_limit_V > 0 ? cs.v_limit_V : cs.tec_vmax_V;
                const bool cooling = ctrlP < 0;
                const double Th = cooling ? Ts : Tp, Tc = cooling ? Tp : Ts;
                const double Q = std::fabs(ctrlP);
                double I;
                if (cooling) {
                    const double disc = S * S * Tc * Tc - 2 * Rm * Q;
                    I = disc >= 0 ? (S * Tc - std::sqrt(disc)) / Rm : S * Tc / Rm;
                    if (disc < 0) ctrlSat = true;
                } else {
                    I = (-S * Th + std::sqrt(S * S * Th * Th + 2 * Rm * Q)) / Rm;
                }
                const double Imax = std::min(cs.tec_imax_A, std::max(0.0, (Vlim - S * (Th - Tc)) / Rm));
                if (I > Imax) {
                    I = Imax;
                    ctrlSat = true;
                }
                const double Qc = S * I * Tc - 0.5 * I * I * Rm, Qh = S * I * Th + 0.5 * I * I * Rm;
                const double qPlate = cooling ? -Qc : Qh;      // calor que entra en la placa
                const double qSink = cooling ? Qh : -Qc;       // calor que entra en el disipador
                for (int c : ctrlCells) srcW[c] += qPlate * C[c] / ctrlCtot;
                for (int c : sinkCells) srcW[c] += qSink * C[c] / sinkCtot;
                ctrlElec = Qh - Qc;
                ctrlI = I;
                ctrlP = qPlate;
                driverLoss = I * I * cs.r_driver_ohm;
            } else if (peltier) {
                for (int c : ctrlCells) srcW[c] += ctrlP * C[c] / ctrlCtot;
                const double elec = std::fabs(ctrlP) / std::max(1e-3, d.control.cop);
                ctrlElec = elec;
                for (int c : sinkCells) srcW[c] += (-ctrlP + elec) * C[c] / sinkCtot;
            } else {
                for (int c : ctrlCells) srcW[c] += ctrlP * C[c] / ctrlCtot;
                ctrlElec = std::max(0.0, ctrlP);
            }
        }
        // Puentes 3D (explícito).
        for (const auto& br : bridges) {
            double Ta_ = 0, Ca = 0, Tb = 0, Cb = 0;
            for (int c : br.a) {
                Ta_ += C[c] * T[c];
                Ca += C[c];
            }
            for (int c : br.b) {
                Tb += C[c] * T[c];
                Cb += C[c];
            }
            const double q = br.G * (Tb / Cb - Ta_ / Ca);  // de b hacia a
            for (int c : br.a) srcW[c] += q * C[c] / Ca;
            for (int c : br.b) srcW[c] -= q * C[c] / Cb;
        }
        // Mejillas (explícito, con las temperaturas del paso anterior).
        for (const auto& cl : clampSet) {
            double Tref = 0, Cref = 0;
            for (int c : cl.refCells) {
                Tref += C[c] * T[c];
                Cref += C[c];
            }
            Tref /= Cref;
            double out = cl.Gair * (Tref - Ta);
            for (std::size_t k = 0; k < cl.cells.size(); ++k) {
                const double q = cl.G[k] * (Tref - T[cl.cells[k]]);
                srcW[cl.cells[k]] += q;
                out += q;
            }
            for (int c : cl.refCells) srcW[c] -= out * C[c] / Cref;
        }
        if (laserHeat > 0 && !contact.empty())
            for (int c : contact) srcW[c] += laserHeat / contact.size();
        // Evaporación (explícita).
        for (int c = 0; c < N; ++c) evapW[c] = Aevap[c] > 0 ? Aevap[c] * evapFlux(T[c]) : 0.0;

        // Sistema A·T = b.
        for (int c = 0; c < N; ++c) {
            if (R.cell_part[c] < 0) {
                diag[c] = 1;
                b[c] = Ta;
                continue;
            }
            double g = Gconv[c] + Grad[c];
            if (c % nx != nx - 1) g += GE[c];
            if (c % nx != 0) g += GE[c - 1];
            if (c + nx < N) g += GN[c];
            if (c - nx >= 0) g += GN[c - nx];
            diag[c] = C[c] / dt + g;
            b[c] = C[c] / dt * T[c] + (Gconv[c] + Grad[c]) * Ta + srcW[c] - evapW[c];
        }
        // Anclajes: implícitos para las celdas, con la temperatura del anclaje del paso anterior.
        for (const auto& ar : anchorRun)
            for (std::size_t k = 0; k < ar.cells.size(); ++k) {
                diag[ar.cells[k]] += ar.G[k];
                b[ar.cells[k]] += ar.G[k] * ar.T;
            }
        // Celdas de temperatura impuesta.
        const auto coupling = [&](int c, int o) -> double {
            if (o < 0 || o >= N || R.cell_part[o] < 0 || R.cell_part[c] < 0) return 0.0;
            if (o == c + 1 && c % nx != nx - 1) return GE[c];
            if (o == c - 1 && c % nx != 0) return GE[o];
            if (o == c + nx) return GN[c];
            if (o == c - nx) return GN[o];
            return 0.0;
        };
        for (int c = 0; c < N; ++c) {
            if (!fixed[c]) continue;
            diag[c] = 1;
            b[c] = fixedT[c];
            for (int o : {c + 1, c - 1, c + nx, c - nx}) {
                const double G = coupling(c, o);
                if (G > 0 && !fixed[o]) b[o] += G * fixedT[c];
            }
        }
        // Coeficientes de vecinos (0 si el vecino es aire, está fijo o la celda está fija).
        for (int c = 0; c < N; ++c) {
            const bool act = R.cell_part[c] >= 0 && !fixed[c];
            const int nb[4] = {c + 1, c - 1, c + nx, c - nx};
            for (int k = 0; k < 4; ++k) {
                const int o = nb[k];
                const double G = act ? coupling(c, o) : 0.0;
                Gnb[4 * c + k] = (G > 0 && !fixed[o]) ? G : 0.0;
            }
        }
        // Cholesky en banda (orden columna a columna: m = i·nz + j, semiancho de banda nz). La matriz
        // solo cambia cuando cambia el conjunto de celdas de temperatura impuesta.
        if (!factored || fixed != factoredFixed) {
            const int bw = nz;
            Lb.assign(static_cast<std::size_t>(N) * (bw + 1), 0.0);
            const auto at = [&](int i, int k) -> double& { return Lb[static_cast<std::size_t>(i) * (bw + 1) + (i - k)]; };
            for (int c = 0; c < N; ++c) {
                const int m = (c % nx) * nz + c / nx;
                at(m, m) = diag[c];
                if (Gnb[4 * c + 1] != 0) at(m, m - nz) = -Gnb[4 * c + 1];  // vecino x−1
                if (Gnb[4 * c + 3] != 0) at(m, m - 1) = -Gnb[4 * c + 3];   // vecino z−1
            }
            for (int j = 0; j < N; ++j) {
                const int k0 = std::max(0, j - bw);
                double sjj = at(j, j);
                for (int k = k0; k < j; ++k) sjj -= at(j, k) * at(j, k);
                if (!(sjj > 0)) throw std::runtime_error("térmico: matriz no definida positiva");
                const double ljj = std::sqrt(sjj);
                at(j, j) = ljj;
                for (int i = j + 1; i <= std::min(N - 1, j + bw); ++i) {
                    double sij = at(i, j);
                    for (int k = std::max(0, i - bw); k < j; ++k) sij -= at(i, k) * at(j, k);
                    at(i, j) = sij / ljj;
                }
            }
            factored = true;
            factoredFixed = fixed;
        }
        {
            const int bw = nz;
            const auto L = [&](int i, int k) { return Lb[static_cast<std::size_t>(i) * (bw + 1) + (i - k)]; };
            for (int c = 0; c < N; ++c) y[(c % nx) * nz + c / nx] = b[c];
            for (int i = 0; i < N; ++i) {
                double v = y[i];
                for (int k = std::max(0, i - bw); k < i; ++k) v -= L(i, k) * y[k];
                y[i] = v / L(i, i);
            }
            for (int i = N - 1; i >= 0; --i) {
                double v = y[i];
                for (int k = i + 1; k <= std::min(N - 1, i + bw); ++k) v -= L(k, i) * y[k];
                y[i] = v / L(i, i);
            }
            for (int c = 0; c < N; ++c) x[c] = y[(c % nx) * nz + c / nx];
        }

        // Energía que inyectan las celdas de temperatura impuesta (lo necesario para mantenerlas).
        std::vector<double> inj(N, 0.0);
        for (int c = 0; c < N; ++c) {
            if (!fixed[c]) continue;
            double q = C[c] * (x[c] - T[c]) / dt + (Gconv[c] + Grad[c]) * (x[c] - Ta) + evapW[c] - srcW[c];
            for (int o : {c + 1, c - 1, c + nx, c - nx}) q += coupling(c, o) * (x[c] - (o >= 0 && o < N ? x[o] : 0));
            inj[c] = q;
        }
        for (const auto& ar : anchorRun)  // una celda fija también alimenta lo que pasa a los anclajes
            for (std::size_t k = 0; k < ar.cells.size(); ++k)
                if (fixed[ar.cells[k]]) inj[ar.cells[k]] += ar.G[k] * (x[ar.cells[k]] - ar.T);
        double power = 0;
        for (int c = 0; c < N; ++c) {
            if (R.cell_part[c] < 0) continue;
            power += srcW[c] + inj[c] - evapW[c] - (Gconv[c] + Grad[c]) * (x[c] - Ta);
        }
        // Calor que pasa a los anclajes y su nueva temperatura (implícita: estable con cualquier paso).
        for (std::size_t a = 0; a < anchorRun.size(); ++a) {
            auto& ar = anchorRun[a];
            double q = 0, sx = 0;
            for (std::size_t k = 0; k < ar.cells.size(); ++k) {
                q += ar.G[k] * (x[ar.cells[k]] - ar.T);
                sx += ar.G[k] * x[ar.cells[k]];
            }
            power -= q;
            ar.T = (ar.C / dt * ar.T + sx + ar.Gair * Ta) / (ar.C / dt + ar.Gsum + ar.Gair);
            R.anchors[a].T_last = ar.T;
            R.anchors[a].W_last = q;
        }
        cumulativeIn += power * dt;
        T.swap(x);
        for (int c = 0; c < N; ++c)
            if (R.cell_part[c] < 0) T[c] = Ta;

        // Termómetro (primer orden, implícito).
        double tp = 0;
        for (int c : probe) tp += T[c];
        tp /= probe.size();
        reading = (reading + dt / tau * tp) / (1 + dt / tau);

        if (step % every == 0 || step == steps) {
            double E = 0;
            for (int c = 0; c < N; ++c) E += C[c] * T[c];
            record(t, T, evapW, srcW, inj, (E - E0) - cumulativeIn);
            if (useControl) {
                R.control_W.push_back(ctrlP);
                R.control_elec_W.push_back(ctrlElec);
                R.control_I_A.push_back(ctrlI);
            }
            R.T_air.push_back(round3(Ta));
        }
        // Estadística del último 20 % (en cada paso, no solo en los registrados).
        if (step > 0.8 * steps) {
            ++lastN;
            lastElec += ctrlElec;
            lastPumped += std::fabs(ctrlP);
            lastDriver += driverLoss;
            lastSink += sinkW;
            if (ctrlSat || ctrlP <= d.control.p_min_W + 1e-9 || ctrlP >= d.control.p_max_W - 1e-9) ++lastSat;
        }
        R.control_I_peak_A = std::max(R.control_I_peak_A, ctrlI);
        // El aire alrededor de la óptica sigue al calor de la electrónica con su retardo.
        {
            const double target = sc.T_ambient + sc.air_rise_K_W * (Pstatic + driverLoss);
            Ta = target + (Ta - target) * std::exp(-dt / std::max(1e-6, sc.air_tau_s));
        }
        if (step % snapEvery == 0 || step == steps) {
            if (R.snapshot_t.empty() || R.snapshot_t.back() < t - 1e-9) {
                R.snapshot_t.push_back(t);
                std::vector<float> f(N);
                for (int c = 0; c < N; ++c) f[c] = static_cast<float>(T[c]);
                R.snapshots.push_back(std::move(f));
            }
        }
    }
    // Instante a partir del cual el error en °Brix queda por debajo de 0,1.
    R.t_brix_ok = -1;
    for (std::size_t k = R.t.size(); k-- > 0;) {
        if (!std::isfinite(R.brix_est[k]) || !std::isfinite(R.brix_true) || std::fabs(R.brix_est[k] - R.brix_true) >= 0.1) {
            if (k + 1 < R.t.size()) R.t_brix_ok = R.t[k + 1];
            break;
        }
        if (k == 0) R.t_brix_ok = 0;
    }
    // Resumen del control y de la estabilidad en el último 20 % de la simulación.
    {
        const std::size_t k0 = static_cast<std::size_t>(0.8 * R.t.size());
        double mn = 1e300, mx = -1e300, sumP = 0;
        for (std::size_t k = 0; k < R.control_W.size(); ++k) {
            R.control_peak_W = std::max(R.control_peak_W, std::fabs(R.control_W[k]));
            R.control_elec_peak_W = std::max(R.control_elec_peak_W, R.control_elec_W[k]);
        }
        for (std::size_t k = k0; k < R.t.size(); ++k) {
            mn = std::min(mn, R.T_contact[k]);
            mx = std::max(mx, R.T_contact[k]);
            if (k < R.control_W.size()) sumP += R.control_W[k];
        }
        R.T_contact_spread_last = R.t.size() > k0 ? mx - mn : 0.0;
        R.control_mean_last_W = R.t.size() > k0 ? sumP / static_cast<double>(R.t.size() - k0) : 0.0;
        if (lastN > 0) {
            R.control_elec_mean_last_W = lastElec / lastN;
            R.control_cop_last = lastElec > 0 ? lastPumped / lastElec : 0.0;
            R.control_saturated_frac = static_cast<double>(lastSat) / lastN;
            R.driver_loss_mean_last_W = lastDriver / lastN;
            R.sink_removed_last_W = lastSink / lastN;
        }
        R.T_air_last_C = Ta;
        for (std::size_t q = 0; q < R.parts.size(); ++q)
            if (R.parts[q].role == d.control.sink_role && !R.part_mean_T[q].empty()) R.sink_T_last_C = R.part_mean_T[q].back();
    }
    return R;
}

json::Value ThermalResult::toJson(bool include_snapshots) const {
    using json::Value;
    Value v = Value::object();
    v["escenario"] = scenario.toJson();
    Value& g = v["malla"];
    g["nx"] = nx;
    g["nz"] = nz;
    g["x0_mm"] = x0;
    g["z0_mm"] = z0;
    g["dx_mm"] = dx;
    g["pieza"] = Value::array(cell_part);
    Value ps = Value::array();
    for (std::size_t p = 0; p < parts.size(); ++p) {
        const auto& i = parts[p];
        Value pj = Value::object();
        pj["indice"] = static_cast<int>(p);
        pj["nombre"] = i.name;
        pj["rol"] = i.role;
        pj["material"] = i.material;
        pj["k_W_mK"] = i.props.k;
        pj["rho_kg_m3"] = i.props.rho;
        pj["c_J_kgK"] = i.props.c;
        pj["emisividad"] = i.props.emissivity;
        pj["difusividad_mm2_s"] = i.props.diffusivity() * 1e6;
        pj["area_seccion_mm2"] = i.area_mm2;
        pj["profundidad_mm"] = i.depth_mm;
        pj["volumen_cm3"] = i.volume_cm3;
        pj["masa_g"] = i.mass_g;
        pj["capacidad_calorifica_J_K"] = i.heat_capacity_J_K;
        pj["T_inicial_C"] = i.T0;
        Value& s = pj["series"];
        s["T_media_C"] = Value::array(part_mean_T[p]);
        s["energia_almacenada_J"] = Value::array(part_stored_J[p]);
        s["conveccion_W"] = Value::array(part_conv_W[p]);
        s["radiacion_W"] = Value::array(part_rad_W[p]);
        s["evaporacion_W"] = Value::array(part_evap_W[p]);
        s["fuentes_W"] = Value::array(part_source_W[p]);
        ps.push(pj);
    }
    v["piezas"] = ps;
    Value fl = Value::array();
    for (const auto& f : flows) {
        Value fj = Value::object();
        fj["de"] = parts[f.a].role;
        fj["a"] = parts[f.b].role;
        fj["W"] = Value::array(f.W);
        fl.push(fj);
    }
    v["flujos_entre_piezas"] = fl;
    Value& s = v["series"];
    s["t_s"] = Value::array(t);
    s["T_contacto_C"] = Value::array(T_contact);
    s["T_sonda_C"] = Value::array(T_probe);
    s["T_lectura_termometro_C"] = Value::array(T_reading);
    s["balance_energia_J"] = Value::array(balance_J);
    s["nD_real"] = Value::array(nD_true);
    s["nD20_estimado"] = Value::array(nD20_est);
    s["brix_estimado"] = Value::array(brix_est);
    Value& m = v["medida"];
    m["muestra"] = sample;
    m["nD20_real"] = nD20_true;
    m["brix_real"] = std::isfinite(brix_true) ? Value(brix_true) : Value();
    m["t_error_brix_menor_0_1_s"] = t_brix_ok;
    m["zona_contacto_mm"] = Value::array(std::vector<double>{contact_zone_x0, contact_zone_x1});
    m["laser_W_en_muestra"] = laser_W_into_sample;
    if (!control_W.empty()) {
        Value& c = v["control"];
        c["potencia_W"] = Value::array(control_W);
        c["potencia_max_W"] = control_peak_W;
        c["potencia_electrica_W"] = Value::array(control_elec_W);
        c["potencia_electrica_max_W"] = control_elec_peak_W;
        c["potencia_media_final_W"] = control_mean_last_W;
        c["oscilacion_T_contacto_final_C"] = T_contact_spread_last;
        if (!control_I_A.empty() && control_I_peak_A > 0) {
            c["corriente_A"] = Value::array(control_I_A);
            c["corriente_max_A"] = control_I_peak_A;
            c["eficiencia_final"] = control_cop_last;
            c["fraccion_saturada_final"] = control_saturated_frac;
        }
        c["potencia_electrica_media_final_W"] = control_elec_mean_last_W;
        c["T_disipador_final_C"] = sink_T_last_C;
        c["calor_disipador_final_W"] = sink_removed_last_W;
    }
    // Balance eléctrico y calor de la electrónica.
    {
        Value& b = v["electronica"];
        Value lst = Value::array();
        for (const auto& [n, w] : scenario.electronics) {
            Value e = Value::object();
            e["nombre"] = n;
            e["W"] = w;
            lst.push(e);
        }
        b["componentes"] = lst;
        b["electronica_W"] = electronics_W;
        b["otro_consumo_W"] = scenario.other_consumption_W;
        b["perdidas_driver_W"] = driver_loss_mean_last_W;
        b["peltier_W"] = control_elec_mean_last_W;
        const double tot = electronics_W + scenario.other_consumption_W + driver_loss_mean_last_W + control_elec_mean_last_W;
        b["total_W"] = tot;
        b["corriente_fuente_A"] = tot / scenario.supply_V;
        b["T_aire_optica_C"] = T_air_last_C;
        b["calentamiento_aire_C"] = T_air_last_C - scenario.T_ambient;
        b["serie_T_aire_C"] = Value::array(T_air);
    }
    // Anclajes (panel, tacos, soportes): nudos concentrados fuera de la sección.
    {
        Value lst = Value::array();
        for (const auto& a : anchors) {
            Value e = Value::object();
            e["nombre"] = a.name;
            e["rol"] = a.role;
            e["material"] = a.material;
            Value t = Value::array();
            for (const auto& r : a.touches) t.push(r);
            e["toca"] = t;
            e["masa_g"] = a.mass_g;
            e["capacidad_calorifica_J_K"] = a.heat_capacity_J_K;
            e["G_contacto_W_K"] = a.G_contact_W_K;
            e["G_aire_W_K"] = a.G_air_W_K;
            e["T_inicial_C"] = a.T0;
            e["T_final_C"] = a.T_last;
            e["calor_recibido_final_W"] = a.W_last;
            lst.push(e);
        }
        v["anclajes"] = lst;
    }
    if (include_snapshots) {
        Value& sn = v["instantaneas"];
        sn["t_s"] = Value::array(snapshot_t);
        Value fr = Value::array();
        for (const auto& f : snapshots) {
            Value a = Value::array();
            for (float x : f) a.push(std::round(x * 1e5) / 1e5);  // 1e-5 °C: el campo |q| = k|∇T| lo necesita
            fr.push(a);
        }
        sn["T_C"] = fr;
    }
    return v;
}

}  // namespace ortmk
