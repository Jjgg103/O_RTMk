// O_RTMk — trazado de rayos 2D en el plano de incidencia: verifica el modelo analítico,
// detecta viñeteo (rayos que no salen por la cara de salida o no entran en la lente) y genera
// la disposición de las piezas para el CAD.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "ortmk/Instrument.hpp"
#include "ortmk/Json.hpp"

namespace ortmk {

struct Vec2 {
    double x = 0, y = 0;
    Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(double s) const { return {x * s, y * s}; }
    double dot(Vec2 o) const { return x * o.x + y * o.y; }
    double cross(Vec2 o) const { return x * o.y - y * o.x; }
};

struct Layout {
    std::array<Vec2, 4> prism{};  // sup. izq., sup. der., inf. der., inf. izq. (cara de medida: y = 0)
    Vec2 exitNormal, exitTangent;    // n̂ (hacia fuera) y t̂ de la cara de salida
    double thetaAxis = 0;            // ángulo interno del rayo axial
    Vec2 exitPoint, entryPoint;      // cruces del rayo axial con las caras de salida/entrada
    Vec2 lensCenter, lensAxis;       // eje de la lente (sentido: alejándose del prisma)
    Vec2 sensorCenter, sensorDir;    // sensorDir: sentido de píxel creciente
    Vec2 ledPosition, ledAxis;       // ledAxis: del prisma hacia el LED
};

Layout computeLayout(const Instrument& in, double lambda_um, double T_prism);

struct TracedRay {
    std::vector<Vec2> points;
    bool ok = false;
    std::string status;      // "sensor", "fondo", "reflexion_total_salida", "fuera_apertura", "fuera_sensor"
    double theta = 0;        // ángulo interno en la cara de medida
    double psi = 0;          // ángulo de salida (respecto a n̂)
    double pixel = 0;        // posición en el sensor (si llega)
};

// Rayo reflejado en el punto (x0, 0) de la cara de medida con ángulo interno θ, hasta el sensor.
TracedRay traceDetection(const Instrument& in, const Layout& L, double theta, double x0, double lambda_um, double T_prism);
// Rayo de iluminación que llega a (x0, 0) con ángulo θ, trazado hacia atrás hasta el plano del LED.
TracedRay traceIllumination(const Instrument& in, const Layout& L, double theta, double x0, double lambda_um, double T_prism);

struct VignettingReport {
    double worst_fraction = 1;     // peor fracción de la mancha que llega al sensor en el rango
    double n_at_worst = 0;
    double max_pixel_error = 0;    // |píxel trazado − píxel analítico| máximo (debe ser ~0)
    json::Value toJson() const;
};
VignettingReport checkVignetting(const Instrument& in, double lambda_um, double T_prism, int n_angles = 41, int n_points = 21);

// Geometría para el CAD (mm): piezas y rayos de ejemplo para n_min, centro y n_max.
json::Value layoutJson(const Instrument& in, double lambda_um, double T_prism);

}  // namespace ortmk
