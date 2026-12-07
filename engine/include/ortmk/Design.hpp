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
    double depth_mm = 10;  // profundidad efectiva en y (volumen / área de la sección)
    double extent_y_mm = 0;  // extensión real en y (caja); 0 ⇒ depth_mm
    std::vector<Polygon> polygons;  // sección por y = 0 (puede tener varias regiones)

    bool contains(Vec2 p) const;
    double area_mm2() const;
};

// Anclaje: pieza que no entra en la sección (panel, tacos, soportes) pero toca piezas térmicas. El modelo
// térmico la trata como un nudo concentrado (su capacidad calorífica y su pérdida al aire) unido a las celdas
// que toca. El exportador saca del CAD el área de cada contacto y su huella en el plano xz.
struct DesignAnchorContact {
    std::string role;          // pieza térmica tocada (base, prisma, …)
    double area_mm2 = 0;
    double x0 = 0, z0 = 0, x1 = 0, z1 = 0;  // huella del contacto en el plano xz (mm)
    bool face_y = true;        // contacto por una cara ±y (las que el modelo 2D trata como aletas)
};

struct DesignAnchor {
    std::string name, role, material;
    double volume_mm3 = 0;
    double air_area_mm2 = 0;   // superficie al aire (la total menos los contactos)
    double thickness_mm = 1;   // espesor en la dirección normal a los contactos
    std::vector<DesignAnchorContact> contacts;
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

// Sensor de línea colocado sobre la «pantalla» (M2): la línea de la pantalla es la fila de píxeles,
// con el píxel 0 en el origen y avanzando en la dirección de lectura.
struct DetectorSpec {
    bool present = false;
    std::string model = "TCD1304";
    int pixels = 3648;
    double pitch_um = 8.0;
    double full_well_e = 1.0e5;    // electrones del pozo lleno
    double read_noise_e = 40.0;
    double dark_e = 300.0;         // corriente de oscuridad integrada (electrones, se resta con la oscuridad)
    int adc_bits = 12;             // conversor (p. ej. el ADC de 12 bits de un ESP32/STM32)
    double peak_fraction = 0.7;    // señal de la referencia respecto al pozo lleno
    double speckle_contrast = 0.03; // moteado residual tras dividir por la referencia (σ relativa)
    double speckle_grain_px = 6.0; // tamaño del grano de moteado en la fila, píxeles
    int frames = 16;               // lecturas promediadas por medida
    bool speckle_varies = true;    // moteado distinto en cada lectura (varilla movida por un motor de vibración)
    double blur_px = 1.5;          // σ adicional (difracción en la ventana, difusión de carga)

    double pitch_mm() const { return pitch_um * 1e-3; }
    double length_mm() const { return pixels * pitch_mm(); }
};

// Control de temperatura de la placa (M2): un actuador (Peltier o resistencia) en la pieza «rol»
// con un PID que lee el termómetro del diseño.
struct ControlSpec {
    bool present = false;
    std::string actuator = "peltier";  // peltier (calienta y enfría) o resistencia (solo calienta)
    std::string role = "peltier";      // pieza del actuador
    std::string plate_role = "base";   // pieza que se controla (cara fría/caliente de la Peltier que la toca)
    std::string sink_role = "disipador";  // pieza que recibe el calor bombeado (Peltier)
    double cop = 0.6;                  // calor bombeado / potencia eléctrica, si no hay datos del módulo
    // Datos de catálogo del módulo Peltier (si tec_imax_A > 0 se usa el modelo físico: Seebeck S = Vmax/Th,
    // R = Vmax·(Th − ΔTmax)/(Imax·Th); la conducción entre caras ya la pone el material del módulo en la malla).
    double tec_imax_A = 0, tec_vmax_V = 0, tec_dtmax_K = 0, tec_th_K = 300.0;
    double v_limit_V = 0;              // tensión máxima que da el driver (0 ⇒ Vmax del módulo)
    double r_driver_ohm = 0;           // resistencia del puente H + bobina: pérdidas I²R en la electrónica
    double setpoint_C = 20.0;
    double p_max_W = 6.0;              // calor máximo que se bombea hacia la placa
    double p_min_W = -4.0;             // calor máximo que se extrae (0 con resistencia)
    double kp = 2.0, ki = 0.02, kd = 0.0;  // W/K, W/(K·s), W·s/K
    double prism_offset_C = 0.3;       // diferencia típica prisma–muestra con la placa controlada
};

struct Design {
    std::string model = "M1";
    std::string source;          // archivo de CAD del que se exportó
    std::vector<DesignPart> parts;
    std::vector<DesignAnchor> anchors;
    LaserSpec laser;
    RodSpec rod;
    ScreenSpec screen;
    ThermometerSpec thermometer;
    DetectorSpec detector;
    ControlSpec control;
    // A priori sobre la dispersión de la muestra (fracción de la del agua) al pasar de λ del láser a
    // 589 nm. Con patrones de sacarosa medidos a la misma λ basta con un valor pequeño.
    double dispersion_prior = 0.20;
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
