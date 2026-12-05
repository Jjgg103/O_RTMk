#include "ortmk/Instrument.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ortmk {

namespace {
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
}

SensorConfig sensorPreset(const std::string& model) {
    SensorConfig s;
    if (model == "TCD1304") {
        s.model = model;
        s.pixels = 3648;
        s.pitch_um = 8.0;
        s.full_well_e = 1.0e5;
        s.read_noise_e = 40.0;
        s.adc_bits = 12;
    } else if (model == "ILX554B") {
        s.model = model;
        s.pixels = 2048;
        s.pitch_um = 14.0;
        s.full_well_e = 2.0e5;
        s.read_noise_e = 50.0;
        s.adc_bits = 12;
    } else if (model == "TSL1401") {
        s.model = model;
        s.pixels = 128;
        s.pitch_um = 63.5;
        s.full_well_e = 2.0e5;
        s.read_noise_e = 100.0;
        s.adc_bits = 10;
        s.subsamples = 16;
        s.dark_e = 1000.0;
    } else {
        throw std::runtime_error("sensor desconocido «" + model + "» (TCD1304, ILX554B, TSL1401)");
    }
    return s;
}

const Glass& Instrument::glass() const { return glassByName(prism.glass); }

double Instrument::prismIndex(double lambda_um, double T_C) const {
    const Glass& g = glass();
    const double n20 = g.sellmeier(lambda_um);
    const SchottThermal& th = prism.thermal.isZero() ? g.thermal : prism.thermal;
    return n20 + th.deltaN(n20, lambda_um, T_C);
}

double Instrument::pixelToExitAngle(double px) const {
    return psiAxis() + std::atan((px - sensor.p0()) * sensor.pitch_mm() / lens.focal_mm);
}

double Instrument::exitAngleToPixel(double psi) const {
    return sensor.p0() + lens.focal_mm * std::tan(psi - psiAxis()) / sensor.pitch_mm();
}

double Instrument::exitToInternal(double psi, double np) const {
    const double s = std::sin(psi) / np;
    if (std::fabs(s) > 1) return kNaN;
    return beta() + std::asin(s);
}

double Instrument::internalToExit(double theta, double np) const {
    const double s = np * std::sin(theta - beta());
    if (std::fabs(s) > 1) return kNaN;
    return std::asin(s);
}

double Instrument::pixelToIndex(double px, double lambda_um, double T_prism) const {
    const double np = prismIndex(lambda_um, T_prism);
    return np * std::sin(exitToInternal(pixelToExitAngle(px), np));
}

double Instrument::indexToPixel(double n, double lambda_um, double T_prism) const {
    const double np = prismIndex(lambda_um, T_prism);
    if (!(n > 0 && n < np)) return kNaN;
    const double psi = internalToExit(std::asin(n / np), np);
    if (!std::isfinite(psi) || std::fabs(psi - psiAxis()) >= kPi / 2) return kNaN;
    return exitAngleToPixel(psi);
}

double Instrument::indexPerPixel(double n, double lambda_um, double T_prism) const {
    const double p = indexToPixel(n, lambda_um, T_prism);
    if (!std::isfinite(p)) return kNaN;
    return (pixelToIndex(p + 0.5, lambda_um, T_prism) - pixelToIndex(p - 0.5, lambda_um, T_prism));
}

std::pair<double, double> Instrument::sensorRange(double lambda_um, double T_prism) const {
    return {pixelToIndex(-0.5, lambda_um, T_prism), pixelToIndex(sensor.pixels - 0.5, lambda_um, T_prism)};
}

// ---- JSON ------------------------------------------------------------------------
json::Value Instrument::toJson() const {
    using json::Value;
    Value v = Value::object();
    Value& p = v["prisma"];
    p["vidrio"] = prism.glass;
    p["beta_deg"] = prism.beta_deg;
    p["ancho_mm"] = prism.top_width_mm;
    p["alto_mm"] = prism.height_mm;
    p["profundidad_mm"] = prism.depth_mm;
    Value& t = p["termico_schott"];
    t["D0"] = prism.thermal.D0;
    t["D1"] = prism.thermal.D1;
    t["D2"] = prism.thermal.D2;
    t["E0"] = prism.thermal.E0;
    t["E1"] = prism.thermal.E1;
    t["lambda_tk_um"] = prism.thermal.lambdaTK_um;
    Value& s = v["fuente"];
    s["centro_nm"] = source.center_nm;
    s["fwhm_nm"] = source.fwhm_nm;
    s["muestras_espectrales"] = source.spectral_samples;
    s["centro_angular_deg"] = source.angular_center_deg;
    s["semiancho_angular_deg"] = source.angular_halfwidth_deg;
    s["orden_perfil"] = source.flatness;
    s["distancia_mm"] = source.distance_mm;
    s["semiancho_mancha_mm"] = source.spot_halfwidth_mm;
    Value& l = v["lente"];
    l["focal_mm"] = lens.focal_mm;
    l["eje_deg"] = lens.axis_deg;
    l["apertura_mm"] = lens.aperture_mm;
    l["distancia_mm"] = lens.distance_mm;
    l["desenfoque_px"] = lens.blur_px;
    Value& c = v["sensor"];
    c["modelo"] = sensor.model;
    c["pixeles"] = sensor.pixels;
    c["paso_um"] = sensor.pitch_um;
    c["pixel_eje"] = sensor.p0();
    c["pozo_e"] = sensor.full_well_e;
    c["ruido_lectura_e"] = sensor.read_noise_e;
    c["oscuridad_e"] = sensor.dark_e;
    c["bits_adc"] = sensor.adc_bits;
    c["fraccion_pico"] = sensor.peak_fraction;
    c["submuestras"] = sensor.subsamples;
    Value& r = v["rango"];
    r["n_min"] = n_min;
    r["n_max"] = n_max;
    return v;
}

Instrument Instrument::fromJson(const json::Value& v) {
    Instrument in = defaultInstrument();  // los campos ausentes toman el diseño de referencia
    if (const auto* p = v.find("prisma")) {
        in.prism.glass = p->getString("vidrio", in.prism.glass);
        in.prism.beta_deg = p->get("beta_deg", in.prism.beta_deg);
        in.prism.top_width_mm = p->get("ancho_mm", in.prism.top_width_mm);
        in.prism.height_mm = p->get("alto_mm", in.prism.height_mm);
        in.prism.depth_mm = p->get("profundidad_mm", in.prism.depth_mm);
        if (const auto* t = p->find("termico_schott")) {
            in.prism.thermal.D0 = t->get("D0", 0);
            in.prism.thermal.D1 = t->get("D1", 0);
            in.prism.thermal.D2 = t->get("D2", 0);
            in.prism.thermal.E0 = t->get("E0", 0);
            in.prism.thermal.E1 = t->get("E1", 0);
            in.prism.thermal.lambdaTK_um = t->get("lambda_tk_um", 0);
        }
    }
    if (const auto* s = v.find("fuente")) {
        in.source.center_nm = s->get("centro_nm", in.source.center_nm);
        in.source.fwhm_nm = s->get("fwhm_nm", in.source.fwhm_nm);
        in.source.spectral_samples = s->getInt("muestras_espectrales", in.source.spectral_samples);
        in.source.angular_center_deg = s->get("centro_angular_deg", in.source.angular_center_deg);
        in.source.angular_halfwidth_deg = s->get("semiancho_angular_deg", in.source.angular_halfwidth_deg);
        in.source.flatness = s->getInt("orden_perfil", in.source.flatness);
        in.source.distance_mm = s->get("distancia_mm", in.source.distance_mm);
        in.source.spot_halfwidth_mm = s->get("semiancho_mancha_mm", in.source.spot_halfwidth_mm);
    }
    if (const auto* l = v.find("lente")) {
        in.lens.focal_mm = l->get("focal_mm", in.lens.focal_mm);
        in.lens.axis_deg = l->get("eje_deg", in.lens.axis_deg);
        in.lens.aperture_mm = l->get("apertura_mm", in.lens.aperture_mm);
        in.lens.distance_mm = l->get("distancia_mm", in.lens.distance_mm);
        in.lens.blur_px = l->get("desenfoque_px", in.lens.blur_px);
    }
    if (const auto* c = v.find("sensor")) {
        const std::string model = c->getString("modelo", in.sensor.model);
        try {
            in.sensor = sensorPreset(model);
        } catch (const std::exception&) {
            in.sensor.model = model;  // sensor personalizado: se usan los campos dados
        }
        in.sensor.pixels = c->getInt("pixeles", in.sensor.pixels);
        in.sensor.pitch_um = c->get("paso_um", in.sensor.pitch_um);
        in.sensor.center_px = c->get("pixel_eje", -1);
        in.sensor.full_well_e = c->get("pozo_e", in.sensor.full_well_e);
        in.sensor.read_noise_e = c->get("ruido_lectura_e", in.sensor.read_noise_e);
        in.sensor.dark_e = c->get("oscuridad_e", in.sensor.dark_e);
        in.sensor.adc_bits = c->getInt("bits_adc", in.sensor.adc_bits);
        in.sensor.peak_fraction = c->get("fraccion_pico", in.sensor.peak_fraction);
        in.sensor.subsamples = c->getInt("submuestras", in.sensor.subsamples);
    }
    if (const auto* r = v.find("rango")) {
        in.n_min = r->get("n_min", in.n_min);
        in.n_max = r->get("n_max", in.n_max);
    }
    if (in.sensor.pixels < 8 || in.sensor.pitch_um <= 0 || in.lens.focal_mm <= 0)
        throw std::runtime_error("configuración: sensor o lente no válidos");
    (void)in.glass();  // valida el nombre del vidrio
    return in;
}

// ---- diseño ----------------------------------------------------------------------
Instrument designInstrument(const DesignRequest& r) {
    Instrument in;
    in.prism.glass = r.glass;
    in.source.center_nm = r.center_nm;
    in.sensor = sensorPreset(r.sensor);
    in.n_min = r.n_min;
    in.n_max = r.n_max;
    const double lambda = r.center_nm * 1e-3;
    const double np = in.glass().index(lambda);
    if (!(r.n_min < r.n_max) || r.n_max >= 0.995 * np)
        throw std::runtime_error("diseño: el rango debe cumplir n_min < n_max < 0,995·n_prisma");
    if (!(r.fill > 0 && r.fill <= 1)) throw std::runtime_error("diseño: «fill» debe estar en (0, 1]");

    const double th1 = std::asin(r.n_min / np), th2 = std::asin(r.n_max / np);
    in.prism.beta_deg = 0.5 * (th1 + th2) / kDeg;
    const double psi1 = in.internalToExit(th1, np), psi2 = in.internalToExit(th2, np);
    in.lens.axis_deg = 0.5 * (psi1 + psi2) / kDeg;
    const double half = std::max(std::fabs(std::tan(psi1 - in.psiAxis())), std::fabs(std::tan(psi2 - in.psiAxis())));
    in.lens.focal_mm = r.fill * in.sensor.length_mm() / 2.0 / half;

    // Prisma: trapecio con la cara de medida de ancho W; alto = 60 % del vértice del triángulo.
    in.prism.top_width_mm = r.top_width_mm;
    in.prism.height_mm = 0.6 * (r.top_width_mm / 2.0) * std::tan(in.beta());
    in.prism.depth_mm = std::max(8.0, 0.5 * r.top_width_mm);

    // Iluminación: cubre el rango de ángulos críticos con 20 % de margen a cada lado.
    in.source.angular_center_deg = in.prism.beta_deg;
    in.source.angular_halfwidth_deg = 0.6 * (th2 - th1) / kDeg;
    in.source.spot_halfwidth_mm = r.top_width_mm / 10.0;

    // Lente: a 15 mm de la cara de salida; apertura para el abanico de ángulos y la mancha.
    in.lens.distance_mm = 15.0;
    const double fan = 2.0 * in.lens.distance_mm * std::tan(std::max(std::fabs(psi1 - in.psiAxis()), std::fabs(psi2 - in.psiAxis())));
    const double need = fan + 2.0 * in.source.spot_halfwidth_mm;
    in.lens.aperture_mm = std::max(12.7, std::ceil(1.25 * need));
    return in;
}

Instrument defaultInstrument() { return designInstrument(DesignRequest{}); }

}  // namespace ortmk
