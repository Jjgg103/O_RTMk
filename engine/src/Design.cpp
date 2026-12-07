#include "ortmk/Design.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ortmk {

namespace {

Vec2 vec(const json::Value& a) {
    const auto& it = a.items();
    if (it.size() < 2) throw std::runtime_error("diseño: se esperaba un punto [x, z]");
    return {it[0].asNumber(), it[1].asNumber()};
}

json::Value pt(Vec2 v) {
    json::Value a = json::Value::array();
    a.push(v.x);
    a.push(v.y);
    return a;
}

Vec2 unitVec(Vec2 v) {
    const double n = std::sqrt(v.dot(v));
    if (!(n > 0)) throw std::runtime_error("diseño: dirección nula");
    return v * (1.0 / n);
}

}  // namespace

bool pointInPolygon(const Polygon& poly, Vec2 p) {
    bool inside = false;
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const Vec2 a = poly[i], b = poly[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) inside = !inside;
    }
    return inside;
}

double polygonArea(const Polygon& poly) {
    double s = 0;
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) s += poly[j].cross(poly[i]);
    return 0.5 * s;
}

double distanceToBoundary(const Polygon& poly, Vec2 p) {
    double best = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const Vec2 a = poly[j], b = poly[i], e = b - a;
        const double L2 = e.dot(e);
        const double t = L2 > 0 ? std::clamp((p - a).dot(e) / L2, 0.0, 1.0) : 0.0;
        const Vec2 q = a + e * t - p;
        best = std::min(best, std::sqrt(q.dot(q)));
    }
    return best;
}

bool DesignPart::contains(Vec2 p) const {
    for (const auto& poly : polygons)
        if (pointInPolygon(poly, p)) return true;
    return false;
}

double DesignPart::area_mm2() const {
    double a = 0;
    for (const auto& poly : polygons) a += std::fabs(polygonArea(poly));
    return a;
}

const DesignPart* Design::part(const std::string& role) const {
    for (const auto& p : parts)
        if (p.role == role) return &p;
    return nullptr;
}

const DesignPart& Design::require(const std::string& role) const {
    const DesignPart* p = part(role);
    if (!p) throw std::runtime_error("diseño: falta una pieza con rol «" + role + "»");
    return *p;
}

Design Design::fromJson(const json::Value& v) {
    Design d;
    d.model = v.getString("modelo", d.model);
    d.source = v.getString("fuente_cad", "");
    if (const auto* ps = v.find("parametros")) d.parameters = *ps;
    for (const auto& pj : v.at("piezas").items()) {
        DesignPart p;
        p.name = pj.getString("nombre", "");
        p.role = pj.getString("rol", "");
        p.material = pj.getString("material", "");
        p.depth_mm = pj.get("profundidad_mm", p.depth_mm);
        p.extent_y_mm = pj.get("extension_y_mm", p.depth_mm);
        for (const auto& polyj : pj.at("poligonos").items()) {
            Polygon poly;
            for (const auto& q : polyj.items()) poly.push_back(vec(q));
            if (poly.size() >= 3) p.polygons.push_back(std::move(poly));
        }
        if (p.polygons.empty()) throw std::runtime_error("diseño: la pieza «" + p.name + "» no tiene sección en y = 0");
        d.parts.push_back(std::move(p));
    }
    if (const auto* an = v.find("anclajes"))
        for (const auto& aj : an->items()) {
            DesignAnchor a;
            a.name = aj.getString("nombre", "");
            a.role = aj.getString("rol", "");
            a.material = aj.getString("material", "");
            a.volume_mm3 = aj.get("volumen_mm3", 0.0);
            a.air_area_mm2 = aj.get("area_aire_mm2", 0.0);
            a.thickness_mm = aj.get("espesor_mm", a.thickness_mm);
            if (const auto* cs = aj.find("contactos"))
                for (const auto& cj : cs->items()) {
                    DesignAnchorContact c;
                    c.role = cj.getString("rol", "");
                    c.area_mm2 = cj.get("area_mm2", 0.0);
                    if (const auto* bx = cj.find("caja_xz"); bx && bx->items().size() == 4) {
                        c.x0 = bx->items()[0].asNumber();
                        c.z0 = bx->items()[1].asNumber();
                        c.x1 = bx->items()[2].asNumber();
                        c.z1 = bx->items()[3].asNumber();
                    }
                    c.face_y = cj.getBool("cara_y", true);
                    a.contacts.push_back(c);
                }
            if (!a.contacts.empty() && a.volume_mm3 > 0) d.anchors.push_back(std::move(a));
        }
    if (const auto* l = v.find("laser")) {
        d.laser.origin = vec(l->at("origen"));
        d.laser.direction = unitVec(vec(l->at("direccion")));
        d.laser.wavelength_nm = l->get("longitud_onda_nm", d.laser.wavelength_nm);
        d.laser.power_mW = l->get("potencia_mW", d.laser.power_mW);
        d.laser.beam_diameter_mm = l->get("diametro_haz_mm", d.laser.beam_diameter_mm);
        d.laser.polarization_deg = l->get("polarizacion_deg", d.laser.polarization_deg);
        d.laser.wavelength_tolerance_nm = l->get("tolerancia_longitud_onda_nm", d.laser.wavelength_tolerance_nm);
        d.laser.divergence_mrad = l->get("divergencia_mrad", d.laser.divergence_mrad);
    }
    if (const auto* r = v.find("varilla")) {
        d.rod.present = true;
        d.rod.center = vec(r->at("centro"));
        d.rod.radius_mm = r->get("radio_mm", d.rod.radius_mm);
        d.rod.material = r->getString("material", d.rod.material);
    }
    if (const auto* s = v.find("pantalla")) {
        d.screen.origin = vec(s->at("origen"));
        d.screen.direction = unitVec(vec(s->at("direccion")));
        d.screen.length_mm = s->get("longitud_mm", d.screen.length_mm);
        d.screen.resolution_mm = s->get("resolucion_mm", d.screen.resolution_mm);
        d.screen.judgement_mm = s->get("juicio_borde_mm", d.screen.judgement_mm);
    }
    if (const auto* t = v.find("termometro")) {
        d.thermometer.present = true;
        d.thermometer.tip = vec(t->at("punta"));
        d.thermometer.accuracy_C = t->get("exactitud_C", d.thermometer.accuracy_C);
        d.thermometer.resolution_C = t->get("resolucion_C", d.thermometer.resolution_C);
        d.thermometer.tau_s = t->get("tau_s", d.thermometer.tau_s);
    }
    if (const auto* x = v.find("detector")) {
        DetectorSpec& q = d.detector;
        q.present = true;
        q.model = x->getString("modelo", q.model);
        q.pixels = static_cast<int>(x->get("pixeles", static_cast<double>(q.pixels)));
        q.pitch_um = x->get("paso_um", q.pitch_um);
        q.full_well_e = x->get("pozo_e", q.full_well_e);
        q.read_noise_e = x->get("ruido_lectura_e", q.read_noise_e);
        q.dark_e = x->get("oscuridad_e", q.dark_e);
        q.adc_bits = static_cast<int>(x->get("bits_adc", static_cast<double>(q.adc_bits)));
        q.peak_fraction = x->get("fraccion_pico", q.peak_fraction);
        q.speckle_contrast = x->get("moteado_contraste", q.speckle_contrast);
        q.speckle_grain_px = x->get("moteado_grano_px", q.speckle_grain_px);
        q.frames = static_cast<int>(x->get("lecturas_promediadas", static_cast<double>(q.frames)));
        q.speckle_varies = x->getBool("moteado_variable", q.speckle_varies);
        q.blur_px = x->get("desenfoque_px", q.blur_px);
        if (q.pixels < 16 || !(q.pitch_um > 0)) throw std::runtime_error("diseño: detector con píxeles o paso no válidos");
    }
    if (const auto* x = v.find("control")) {
        ControlSpec& c = d.control;
        c.present = true;
        c.actuator = x->getString("actuador", c.actuator);
        c.role = x->getString("rol", c.role);
        c.plate_role = x->getString("rol_placa", c.plate_role);
        c.sink_role = x->getString("rol_disipador", c.sink_role);
        c.cop = x->get("cop", c.cop);
        c.tec_imax_A = x->get("tec_imax_A", c.tec_imax_A);
        c.tec_vmax_V = x->get("tec_vmax_V", c.tec_vmax_V);
        c.tec_dtmax_K = x->get("tec_dtmax_K", c.tec_dtmax_K);
        c.tec_th_K = x->get("tec_th_K", c.tec_th_K);
        c.v_limit_V = x->get("v_limite_V", c.v_limit_V);
        c.r_driver_ohm = x->get("r_driver_ohm", c.r_driver_ohm);
        c.setpoint_C = x->get("consigna_C", c.setpoint_C);
        c.p_max_W = x->get("p_max_W", c.p_max_W);
        c.p_min_W = x->get("p_min_W", c.actuator == "peltier" ? c.p_min_W : 0.0);
        c.kp = x->get("kp_W_K", c.kp);
        c.ki = x->get("ki_W_Ks", c.ki);
        c.kd = x->get("kd_Ws_K", c.kd);
        c.prism_offset_C = x->get("desfase_prisma_C", c.prism_offset_C);
    }
    d.dispersion_prior = v.get("prior_dispersion", d.dispersion_prior);
    return d;
}

Design Design::load(const std::string& path) { return fromJson(json::parseFile(path)); }

json::Value Design::toJson() const {
    json::Value v = json::Value::object();
    v["modelo"] = model;
    v["fuente_cad"] = source;
    json::Value ps = json::Value::array();
    for (const auto& p : parts) {
        json::Value pj = json::Value::object();
        pj["nombre"] = p.name;
        pj["rol"] = p.role;
        pj["material"] = p.material;
        pj["profundidad_mm"] = p.depth_mm;
        pj["extension_y_mm"] = p.extent_y_mm;
        json::Value polys = json::Value::array();
        for (const auto& poly : p.polygons) {
            json::Value a = json::Value::array();
            for (const auto& q : poly) a.push(pt(q));
            polys.push(a);
        }
        pj["poligonos"] = polys;
        ps.push(pj);
    }
    v["piezas"] = ps;
    if (!anchors.empty()) {
        json::Value an = json::Value::array();
        for (const auto& a : anchors) {
            json::Value aj = json::Value::object();
            aj["nombre"] = a.name;
            aj["rol"] = a.role;
            aj["material"] = a.material;
            aj["volumen_mm3"] = a.volume_mm3;
            aj["area_aire_mm2"] = a.air_area_mm2;
            aj["espesor_mm"] = a.thickness_mm;
            json::Value cs = json::Value::array();
            for (const auto& c : a.contacts) {
                json::Value cj = json::Value::object();
                cj["rol"] = c.role;
                cj["area_mm2"] = c.area_mm2;
                cj["caja_xz"] = json::Value::array(std::vector<double>{c.x0, c.z0, c.x1, c.z1});
                cj["cara_y"] = c.face_y;
                cs.push(cj);
            }
            aj["contactos"] = cs;
            an.push(aj);
        }
        v["anclajes"] = an;
    }
    json::Value& l = v["laser"];
    l["origen"] = pt(laser.origin);
    l["direccion"] = pt(laser.direction);
    l["longitud_onda_nm"] = laser.wavelength_nm;
    l["potencia_mW"] = laser.power_mW;
    l["diametro_haz_mm"] = laser.beam_diameter_mm;
    l["polarizacion_deg"] = laser.polarization_deg;
    l["tolerancia_longitud_onda_nm"] = laser.wavelength_tolerance_nm;
    l["divergencia_mrad"] = laser.divergence_mrad;
    if (rod.present) {
        json::Value& r = v["varilla"];
        r["centro"] = pt(rod.center);
        r["radio_mm"] = rod.radius_mm;
        r["material"] = rod.material;
    }
    json::Value& s = v["pantalla"];
    s["origen"] = pt(screen.origin);
    s["direccion"] = pt(screen.direction);
    s["longitud_mm"] = screen.length_mm;
    s["resolucion_mm"] = screen.resolution_mm;
    s["juicio_borde_mm"] = screen.judgement_mm;
    if (thermometer.present) {
        json::Value& t = v["termometro"];
        t["punta"] = pt(thermometer.tip);
        t["exactitud_C"] = thermometer.accuracy_C;
        t["resolucion_C"] = thermometer.resolution_C;
        t["tau_s"] = thermometer.tau_s;
    }
    if (detector.present) {
        json::Value& x = v["detector"];
        x["modelo"] = detector.model;
        x["pixeles"] = detector.pixels;
        x["paso_um"] = detector.pitch_um;
        x["pozo_e"] = detector.full_well_e;
        x["ruido_lectura_e"] = detector.read_noise_e;
        x["oscuridad_e"] = detector.dark_e;
        x["bits_adc"] = detector.adc_bits;
        x["fraccion_pico"] = detector.peak_fraction;
        x["moteado_contraste"] = detector.speckle_contrast;
        x["moteado_grano_px"] = detector.speckle_grain_px;
        x["lecturas_promediadas"] = detector.frames;
        x["moteado_variable"] = detector.speckle_varies;
        x["desenfoque_px"] = detector.blur_px;
    }
    if (control.present) {
        json::Value& x = v["control"];
        x["actuador"] = control.actuator;
        x["rol"] = control.role;
        x["rol_placa"] = control.plate_role;
        x["rol_disipador"] = control.sink_role;
        x["cop"] = control.cop;
        if (control.tec_imax_A > 0) {
            x["tec_imax_A"] = control.tec_imax_A;
            x["tec_vmax_V"] = control.tec_vmax_V;
            x["tec_dtmax_K"] = control.tec_dtmax_K;
            x["tec_th_K"] = control.tec_th_K;
            x["v_limite_V"] = control.v_limit_V;
            x["r_driver_ohm"] = control.r_driver_ohm;
        }
        x["consigna_C"] = control.setpoint_C;
        x["p_max_W"] = control.p_max_W;
        x["p_min_W"] = control.p_min_W;
        x["kp_W_K"] = control.kp;
        x["ki_W_Ks"] = control.ki;
        x["kd_Ws_K"] = control.kd;
        x["desfase_prisma_C"] = control.prism_offset_C;
    }
    v["prior_dispersion"] = dispersion_prior;
    if (!parameters.isNull()) v["parametros"] = parameters;
    return v;
}

}  // namespace ortmk
