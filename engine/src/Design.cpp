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
        for (const auto& polyj : pj.at("poligonos").items()) {
            Polygon poly;
            for (const auto& q : polyj.items()) poly.push_back(vec(q));
            if (poly.size() >= 3) p.polygons.push_back(std::move(poly));
        }
        if (p.polygons.empty()) throw std::runtime_error("diseño: la pieza «" + p.name + "» no tiene sección en y = 0");
        d.parts.push_back(std::move(p));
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
    if (!parameters.isNull()) v["parametros"] = parameters;
    return v;
}

}  // namespace ortmk
