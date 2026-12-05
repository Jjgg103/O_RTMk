// O_RTMk — diseño exportado del CAD (FreeCAD → JSON): piezas con su sección en el plano de
// incidencia (y = 0), materiales y elementos ópticos. El motor hace las cuentas sobre esta
// geometría, así que cualquier cambio en el CAD se refleja en los resultados.
//
// Coordenadas: x horizontal y z vertical del CAD (mm); la cara de medida del prisma está en z = 0.
#pragma once

#include <string>
#include <vector>

#include "ortmk/Json.hpp"
#include "ortmk/Raytrace.hpp"

namespace ortmk {

using Polygon = std::vector<Vec2>;

struct DesignPart {
    std::string name;      // nombre del objeto en FreeCAD
    std::string role;      // prisma, muestra, base, termometro, …
    std::string material;  // N-BK7, aluminio, agua, acero_inox, …
    double depth_mm = 10;  // extensión en y (perpendicular al plano)
    std::vector<Polygon> polygons;  // sección por y = 0 (puede tener varias regiones)

    bool contains(Vec2 p) const;
    double area_mm2() const;
};

struct LaserSpec {
    Vec2 origin;           // salida del haz
    Vec2 direction;        // unitario
    double wavelength_nm = 650;
    double power_mW = 5;
    double beam_diameter_mm = 2;  // diámetro 1/e²
    double polarization_deg = 0;  // ángulo del campo eléctrico respecto al plano de incidencia (0 = p)
    double wavelength_tolerance_nm = 5;
    double divergence_mrad = 1.0;     // divergencia (ángulo completo) del haz
};

struct RodSpec {
    bool present = false;
    Vec2 center;
    double radius_mm = 2;
    std::string material = "N-BK7";
};

struct ScreenSpec {
    Vec2 origin;           // cero de la regla
    Vec2 direction;        // sentido de lectura (unitario)
    double length_mm = 150;
    double resolution_mm = 1;  // división mínima de la regla
    double judgement_mm = 0.5; // ± con que el ojo sitúa el quiebre claro/oscuro
};

struct ThermometerSpec {
    bool present = false;
    Vec2 tip;
    double accuracy_C = 1.0;    // exactitud (± a, distribución rectangular)
    double resolution_C = 0.1;
    double tau_s = 8.0;         // constante de tiempo de la sonda
};

struct Design {
    std::string model = "M1";
    std::string source;          // archivo de CAD del que se exportó
    std::vector<DesignPart> parts;
    LaserSpec laser;
    RodSpec rod;
    ScreenSpec screen;
    ThermometerSpec thermometer;
    json::Value parameters;      // hoja de parámetros del CAD (informativa)

    const DesignPart* part(const std::string& role) const;
    const DesignPart& require(const std::string& role) const;

    static Design fromJson(const json::Value& v);
    static Design load(const std::string& path);
    json::Value toJson() const;
};

// Utilidades de polígonos.
bool pointInPolygon(const Polygon& poly, Vec2 p);
double polygonArea(const Polygon& poly);  // con signo (> 0 si es antihorario)
// Distancia de p al contorno del polígono.
double distanceToBoundary(const Polygon& poly, Vec2 p);

}  // namespace ortmk
