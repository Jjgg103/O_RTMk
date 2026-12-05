#include "ortmk/Raytrace.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ortmk {

namespace {

constexpr double kEps = 1e-9;

Vec2 unit(Vec2 v) {
    const double n = std::sqrt(v.dot(v));
    return v * (1.0 / n);
}

// Intersección del rayo p + t·d (t > eps) con el segmento [a, b]. Devuelve t (inf si no corta).
double hitSegment(Vec2 p, Vec2 d, Vec2 a, Vec2 b) {
    const Vec2 e = b - a;
    const double den = d.cross(e);
    if (std::fabs(den) < 1e-15) return std::numeric_limits<double>::infinity();
    const Vec2 ap = a - p;
    const double t = ap.cross(e) / den;
    const double s = ap.cross(d) / den;
    if (t > kEps && s >= -1e-12 && s <= 1 + 1e-12) return t;
    return std::numeric_limits<double>::infinity();
}

// Refracción vectorial; N apunta hacia el medio de incidencia. Devuelve false si hay reflexión total.
bool refract(Vec2 d, Vec2 N, double n1, double n2, Vec2& out) {
    const double eta = n1 / n2;
    const double ci = -N.dot(d);
    const double k = 1.0 - eta * eta * (1.0 - ci * ci);
    if (k < 0) return false;
    out = unit(d * eta + N * (eta * ci - std::sqrt(k)));
    return true;
}

json::Value pt(Vec2 v) {
    json::Value a = json::Value::array();
    a.push(v.x);
    a.push(v.y);
    return a;
}

}  // namespace

Layout computeLayout(const Instrument& in, double lambda_um, double T_prism) {
    Layout L;
    const double b = in.beta();
    const double W = in.prism.top_width_mm, h = in.prism.height_mm;
    const double bottomHalf = W / 2.0 - h / std::tan(b);
    if (bottomHalf <= 0) throw std::runtime_error("prisma: el alto supera el vértice (reduzca alto_mm)");
    L.prism = {Vec2{-W / 2, 0}, Vec2{W / 2, 0}, Vec2{bottomHalf, -h}, Vec2{-bottomHalf, -h}};
    L.exitNormal = {std::sin(b), -std::cos(b)};
    L.exitTangent = {std::cos(b), std::sin(b)};

    const double np = in.prismIndex(lambda_um, T_prism);
    L.thetaAxis = in.exitToInternal(in.psiAxis(), np);
    const Vec2 d{std::sin(L.thetaAxis), -std::cos(L.thetaAxis)};
    // Cruce con la RECTA de la cara de salida (si cae fuera del segmento, el trazado lo detecta como viñeteo).
    const Vec2 e = L.prism[2] - L.prism[1];
    const double t = L.prism[1].cross(e) / d.cross(e);
    L.exitPoint = d * t;
    L.entryPoint = {-L.exitPoint.x, L.exitPoint.y};

    const double pa = in.psiAxis();
    L.lensAxis = L.exitNormal * std::cos(pa) + L.exitTangent * std::sin(pa);
    L.sensorDir = L.exitNormal * (-std::sin(pa)) + L.exitTangent * std::cos(pa);
    L.lensCenter = L.exitPoint + L.lensAxis * in.lens.distance_mm;
    L.sensorCenter = L.lensCenter + L.lensAxis * in.lens.focal_mm;

    // LED en el eje de la iluminación (simétrico respecto a y), en el ángulo central de la fuente.
    const double thIll = (in.source.angular_center_deg > 0 ? in.source.angular_center_deg : in.prism.beta_deg) * kDeg;
    const double psiIll = in.internalToExit(thIll, np);
    const Vec2 outR = L.exitNormal * std::cos(psiIll) + L.exitTangent * std::sin(psiIll);
    L.ledAxis = {-outR.x, outR.y};
    // Punto de entrada del rayo central de la iluminación.
    const Vec2 di{-std::sin(thIll), -std::cos(thIll)};
    const double ti = hitSegment({0, 0}, di, L.prism[3], L.prism[0]);
    const Vec2 entryIll = std::isfinite(ti) ? di * ti : L.entryPoint;
    L.ledPosition = entryIll + L.ledAxis * in.source.distance_mm;
    return L;
}

TracedRay traceDetection(const Instrument& in, const Layout& L, double theta, double x0, double lambda_um, double T_prism) {
    TracedRay r;
    r.theta = theta;
    const double np = in.prismIndex(lambda_um, T_prism);
    const Vec2 p0{x0, 0};
    const Vec2 d{std::sin(theta), -std::cos(theta)};
    r.points.push_back(p0);

    const double tExit = hitSegment(p0, d, L.prism[1], L.prism[2]);
    const double tBottom = hitSegment(p0, d, L.prism[2], L.prism[3]);
    if (!(tExit < tBottom)) {
        r.status = "fondo";
        if (std::isfinite(tBottom)) r.points.push_back(p0 + d * tBottom);
        return r;
    }
    const Vec2 pe = p0 + d * tExit;
    r.points.push_back(pe);
    Vec2 e;
    if (!refract(d, L.exitNormal * -1.0, np, 1.0, e)) {
        r.status = "reflexion_total_salida";
        return r;
    }
    r.psi = std::atan2(e.dot(L.exitTangent), e.dot(L.exitNormal));

    // Plano de la lente: (q − C)·a = 0.
    const double den = e.dot(L.lensAxis);
    if (den <= 0) {
        r.status = "fuera_apertura";
        return r;
    }
    const double tl = (L.lensCenter - pe).dot(L.lensAxis) / den;
    const Vec2 pl = pe + e * tl;
    r.points.push_back(pl);
    if (std::fabs((pl - L.lensCenter).dot(L.sensorDir)) > in.lens.aperture_mm / 2) {
        r.status = "fuera_apertura";
        return r;
    }
    // Lente ideal enfocada a infinito: los rayos paralelos convergen en f·tan α sobre el plano focal.
    const double tanA = e.dot(L.sensorDir) / den;
    const Vec2 ps = L.sensorCenter + L.sensorDir * (in.lens.focal_mm * tanA);
    r.points.push_back(ps);
    r.pixel = in.sensor.p0() + in.lens.focal_mm * tanA / in.sensor.pitch_mm();
    if (r.pixel < -0.5 || r.pixel > in.sensor.pixels - 0.5) {
        r.status = "fuera_sensor";
        return r;
    }
    r.status = "sensor";
    r.ok = true;
    return r;
}

TracedRay traceIllumination(const Instrument& in, const Layout& L, double theta, double x0, double lambda_um, double T_prism) {
    TracedRay r;
    r.theta = theta;
    const double np = in.prismIndex(lambda_um, T_prism);
    const Vec2 p0{x0, 0};
    const Vec2 d{-std::sin(theta), -std::cos(theta)};  // hacia atrás, hacia la cara de entrada
    r.points.push_back(p0);
    const double tIn = hitSegment(p0, d, L.prism[3], L.prism[0]);
    const double tBottom = hitSegment(p0, d, L.prism[2], L.prism[3]);
    if (!(tIn < tBottom)) {
        r.status = "fondo";
        if (std::isfinite(tBottom)) r.points.push_back(p0 + d * tBottom);
        return r;
    }
    const Vec2 pe = p0 + d * tIn;
    r.points.push_back(pe);
    const Vec2 entryNormal{-std::sin(in.beta()), -std::cos(in.beta())};
    Vec2 e;
    if (!refract(d, entryNormal * -1.0, np, 1.0, e)) {
        r.status = "reflexion_total_salida";
        return r;
    }
    // Hasta el plano del LED (perpendicular a su eje).
    const double den = e.dot(L.ledAxis);
    const double t = den > 0 ? (L.ledPosition - pe).dot(L.ledAxis) / den : in.source.distance_mm;
    r.points.push_back(pe + e * t);
    r.status = "led";
    r.ok = true;
    return r;
}

json::Value VignettingReport::toJson() const {
    json::Value v = json::Value::object();
    v["peor_fraccion_util"] = worst_fraction;
    v["n_en_peor_caso"] = n_at_worst;
    v["error_max_trazado_vs_analitico_px"] = max_pixel_error;
    return v;
}

VignettingReport checkVignetting(const Instrument& in, double lambda_um, double T_prism, int n_angles, int n_points) {
    VignettingReport rep;
    const Layout L = computeLayout(in, lambda_um, T_prism);
    const double np = in.prismIndex(lambda_um, T_prism);
    for (int i = 0; i < n_angles; ++i) {
        const double n = in.n_min + (in.n_max - in.n_min) * i / std::max(1, n_angles - 1);
        const double theta = std::asin(n / np);
        const double analytic = in.indexToPixel(n, lambda_um, T_prism);
        int ok = 0;
        for (int j = 0; j < n_points; ++j) {
            const double x0 = -in.source.spot_halfwidth_mm + 2.0 * in.source.spot_halfwidth_mm * j / std::max(1, n_points - 1);
            const TracedRay tr = traceDetection(in, L, theta, x0, lambda_um, T_prism);
            if (tr.ok) {
                ++ok;
                rep.max_pixel_error = std::max(rep.max_pixel_error, std::fabs(tr.pixel - analytic));
            }
        }
        const double frac = static_cast<double>(ok) / n_points;
        if (frac < rep.worst_fraction) {
            rep.worst_fraction = frac;
            rep.n_at_worst = n;
        }
    }
    return rep;
}

json::Value layoutJson(const Instrument& in, double lambda_um, double T_prism) {
    using json::Value;
    const Layout L = computeLayout(in, lambda_um, T_prism);
    const double np = in.prismIndex(lambda_um, T_prism);
    Value v = Value::object();
    v["unidades"] = "mm";
    v["plano"] = "x horizontal (a lo largo de la cara de medida), y vertical (muestra en y > 0)";
    Value& p = v["prisma"];
    Value poly = Value::array();
    for (const auto& q : L.prism) poly.push(pt(q));
    p["poligono"] = poly;
    p["profundidad_mm"] = in.prism.depth_mm;
    p["vidrio"] = in.prism.glass;
    p["beta_deg"] = in.prism.beta_deg;
    Value& l = v["lente"];
    l["centro"] = pt(L.lensCenter);
    l["eje"] = pt(L.lensAxis);
    l["focal_mm"] = in.lens.focal_mm;
    l["apertura_mm"] = in.lens.aperture_mm;
    Value& s = v["sensor"];
    s["centro"] = pt(L.sensorCenter);
    s["direccion_pixeles"] = pt(L.sensorDir);
    s["normal"] = pt(L.lensAxis);
    s["longitud_activa_mm"] = in.sensor.length_mm();
    s["modelo"] = in.sensor.model;
    Value& d = v["led"];
    d["posicion"] = pt(L.ledPosition);
    d["eje"] = pt(L.ledAxis);
    Value& m = v["mancha"];
    m["semiancho_mm"] = in.source.spot_halfwidth_mm;

    Value rays = Value::array();
    for (const double n : {in.n_min, 0.5 * (in.n_min + in.n_max), in.n_max}) {
        const double theta = std::asin(n / np);
        Value ray = Value::object();
        ray["n"] = n;
        ray["theta_deg"] = theta / kDeg;
        Value pts = Value::array();
        const TracedRay a = traceIllumination(in, L, theta, 0.0, lambda_um, T_prism);
        for (auto it = a.points.rbegin(); it != a.points.rend(); ++it) pts.push(pt(*it));
        const TracedRay b = traceDetection(in, L, theta, 0.0, lambda_um, T_prism);
        for (std::size_t k = 1; k < b.points.size(); ++k) pts.push(pt(b.points[k]));
        ray["puntos"] = pts;
        ray["estado"] = b.status;
        ray["pixel"] = b.ok ? Value(b.pixel) : Value();
        rays.push(ray);
    }
    v["rayos"] = rays;
    return v;
}

}  // namespace ortmk
