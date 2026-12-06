#include "ortmk/InstrumentBudget.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <stdexcept>

#include "ortmk/Optics.hpp"
#include "ortmk/Simulator.hpp"

namespace ortmk {

namespace {

std::string num(double x, int dec) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", dec, x);
    return buf;
}

struct Shot {
    Profile P, R, D;
};

Shot shoot(const Simulator& sim, const Sample& s, const Conditions& c, bool noise, std::mt19937_64& rng, int frames = 1) {
    AcquireOptions ao;
    ao.noise = noise;
    if (noise && frames > 1)
        return {sim.acquireAveraged(s, c, ao, frames, rng), sim.acquireAveraged(AirSample{}, c, ao, frames, rng), sim.darkAveraged(ao, frames, rng)};
    return {sim.acquire(s, c, ao, rng), sim.acquire(AirSample{}, c, ao, rng), sim.dark(ao, rng)};
}

}  // namespace

UncertaintyBudget instrumentUncertaintyBudget(const Instrument& nominal, const Sample& s, const InstrumentBudgetOptions& o) {
    UncertaintyBudget b;
    const double T = o.T_C, sq3 = std::sqrt(3.0);
    const double l0 = nominal.lambda0_um();
    const double n_true = s.index(l0, T).real();
    b.n = s.index(kSodiumD_um, kReferenceT_C).real();
    b.brix = brixFromIndex20(b.n);
    const auto add = [&](const std::string& name, double u, const std::string& note) { b.items.push_back({name, std::fabs(u), note}); };
    const Conditions c{T, T};
    std::mt19937_64 rng(o.seed);
    std::normal_distribution<double> gauss(0.0, 1.0);

    // 1) Calibración: instrumentos con errores de fabricación distintos, calibrados con los patrones
    //    (medidos con ruido); error que les queda en la muestra (medida sin ruido).
    double sum2 = 0;
    int okCal = 0;
    Instrument typical = nominal;  // un instrumento calibrado, para los demás términos
    Instrument typicalReal = nominal;
    for (int k = 0; k < o.calibrations; ++k) {
        Instrument real = nominal;
        real.sensor.center_px = nominal.sensor.p0() + o.error_p0_px * gauss(rng);
        real.prism.beta_deg = nominal.prism.beta_deg + o.error_beta_deg * gauss(rng);
        real.lens.focal_mm = nominal.lens.focal_mm * (1.0 + o.error_focal_rel * gauss(rng));
        const Simulator sim(real);
        std::vector<Standard> stds;
        for (const auto& spec : o.standards) {
            Standard st;
            st.sample = makeSample(spec);
            st.conditions = c;
            const Shot sh = shoot(sim, *st.sample, c, true, rng, o.frames);
            st.profile = sh.P;
            st.reference = sh.R;
            st.dark = sh.D;
            stds.push_back(std::move(st));
        }
        const CalibrationResult cal = calibrate(nominal, stds, o.analysis);
        const Refractometer rf(cal.instrument);
        const Shot sh = shoot(sim, s, c, false, rng);
        const Reading r = rf.analyze(sh.P, sh.R, sh.D, c, o.analysis);
        if (!r.ok) continue;
        const double e = r.n_T - n_true;
        sum2 += e * e;
        ++okCal;
        if (k == 0) {
            typical = cal.instrument;
            typicalReal = real;
        }
    }
    if (okCal < 2) throw std::runtime_error("incertidumbre M3: la calibración simulada no da lecturas");
    const double rmsCal = std::sqrt(sum2 / okCal);
    add("calibración con patrones (errores de fabricación)", rmsCal,
        "RMS de " + std::to_string(okCal) + " instrumentos calibrados con " + std::to_string(o.standards.size()) + " patrones");

    if (o.standards_u > 0)
        add("índice asignado a los patrones", o.standards_u,
            "u = " + num(o.standards_u * 1e6, 1) + "·10⁻⁶ por patrón (agua IAPWS y patrones certificados)");

    // 2) Repetibilidad: medidas repetidas con ruido en un instrumento calibrado.
    const Simulator simT(typicalReal);
    const Refractometer rfT(typical);
    std::vector<double> reps;
    for (int k = 0; k < o.repeats; ++k) {
        const Shot sh = shoot(simT, s, c, true, rng, o.frames);
        const Reading r = rfT.analyze(sh.P, sh.R, sh.D, c, o.analysis);
        if (r.ok) reps.push_back(r.n_T);
    }
    if (reps.size() < 2) throw std::runtime_error("incertidumbre M3: no se encuentra el borde con ruido");
    double m = 0;
    for (double v : reps) m += v;
    m /= reps.size();
    double v2 = 0;
    for (double v : reps) v2 += (v - m) * (v - m);
    add("ruido del sensor (repetibilidad)", std::sqrt(v2 / (reps.size() - 1)), std::to_string(reps.size()) + " medidas de " + std::to_string(std::max(1, o.frames)) + " lectura(s), método " + edgeMethodName(o.analysis.method));

    // 3) Temperatura.
    const double dT = 0.05;
    const double dns = (s.index(kSodiumD_um, T + dT).real() - s.index(kSodiumD_um, T - dT).real()) / (2 * dT);
    const double dnw = (waterIndex(kSodiumD_um, T + dT) - waterIndex(kSodiumD_um, T - dT)) / (2 * dT);
    add("exactitud del sensor de temperatura", dnw * o.thermometer_C / sq3, "±" + num(o.thermometer_C, 2) + " °C, rectangular");
    add("gradiente sensor–cara de medida", dns * o.gradient_C / sq3, "±" + num(o.gradient_C, 2) + " °C en la montura termostatada");
    add("ATC: coeficiente térmico de la muestra ≠ agua", o.atc_prior * std::fabs(dnw) * std::fabs(T - kReferenceT_C) / sq3,
        std::fabs(T - kReferenceT_C) < 1e-9 ? "se mide a 20 °C: no hay corrección" : "±" + num(100 * o.atc_prior, 0) + " % a priori");
    {
        // Prisma más caliente que lo que indica el sensor. Con el dn/dT del catálogo se simula así y se
        // analiza con la T del sensor; si el vidrio no tiene datos térmicos en el catálogo, se toma una
        // cota a priori y se propaga con la geometría: a ψ fijo (mismo píxel), n_s = n_p·sin θ(ψ, n_p).
        const double dnp = typical.prismIndex(l0, T + 1.0) - typical.prismIndex(l0, T);
        const std::string glass = typical.prism.glass;
        if (std::fabs(dnp) > 1e-9) {
            const Shot sh = shoot(simT, s, Conditions{T, T + o.prism_offset_C}, false, rng);
            const Shot sh0 = shoot(simT, s, c, false, rng);
            const double e = rfT.analyze(sh.P, sh.R, sh.D, c, o.analysis).n_T - rfT.analyze(sh0.P, sh0.R, sh0.D, c, o.analysis).n_T;
            add("temperatura del prisma (±" + num(o.prism_offset_C, 2) + " °C)", e / sq3, "dn/dT del " + glass + " (catálogo) y geometría");
        } else {
            const double np0 = typical.prismIndex(l0, T);
            const double psi = typical.internalToExit(std::asin(std::min(1.0, n_true / np0)), np0);
            const double d = o.prism_dndT_prior * o.prism_offset_C;
            const double e = (np0 + d) * std::sin(typical.exitToInternal(psi, np0 + d)) - np0 * std::sin(typical.exitToInternal(psi, np0));
            add("temperatura del prisma (±" + num(o.prism_offset_C, 2) + " °C)", e / sq3,
                "el catálogo no tiene dn/dT del " + glass + ": ±" + num(o.prism_dndT_prior * 1e6, 0) + "·10⁻⁶/K a priori");
        }
    }

    // 4) Longitud de onda central del filtro: los patrones se calibran con su índice a λ0, así que
    //    queda la diferencia de dispersión entre la muestra y el agua.
    {
        const double l1 = l0 + o.wavelength_tol_nm * 1e-3;
        const double ds = s.index(l1, T).real() - s.index(l0, T).real();
        const double dw = waterIndex(l1, T) - waterIndex(l0, T);
        // Si el modelo de la muestra usa la dispersión del agua (sacarosa), la diferencia no se ve: a priori.
        const bool prior = std::fabs(ds - dw) < 1e-3 * std::fabs(dw);
        add("longitud de onda del filtro", (prior ? o.dispersion_prior * dw : ds - dw) / sq3,
            "±" + num(o.wavelength_tol_nm, 1) + " nm; la calibración corrige la parte del agua" +
                (prior ? "; dispersión de la muestra ±" + num(100 * o.dispersion_prior, 0) + " % de la del agua a priori" : ""));
    }

    // 5) Presión: aire de la sala (refracción en la cara de salida) y compresibilidad de la muestra.
    if (o.pressure_items) {
        PressureOptions po = o.pressure;
        po.air_coupling = instrumentAirCoupling(typical, n_true, T);
        po.air_coupling_note = "refracción en la cara de salida del prisma";
        addPressureItems(b, s, n_true, po);
    }

    recomputeBudgetTotals(b);
    return b;
}

void recomputeBudgetTotals(UncertaintyBudget& b) {
    double s2 = 0;
    for (const auto& i : b.items) s2 += i.u_n * i.u_n;
    b.u_n = std::sqrt(s2);
    b.U_n = 2 * b.u_n;
    const double dB = 0.5;
    const double nb = std::isfinite(b.brix) ? b.brix : 0.0;
    const double dndB = (sucroseIndex20(nb + dB) - sucroseIndex20(std::max(0.0, nb - dB))) / (nb + dB - std::max(0.0, nb - dB));
    b.u_brix = b.u_n / dndB;
    b.U_brix = 2 * b.u_brix;
}

double instrumentAirCoupling(const Instrument& in, double n_s, double T) {
    // El aire cambia δ: el índice relativo del prisma pasa a n_p(1 − δ). El rayo sale con ese índice y el
    // instrumento lo invierte con el del catálogo.
    const double l0 = in.lambda0_um();
    const double np = in.prismIndex(l0, T);
    const double th = std::asin(std::min(1.0, n_s / np));
    const double d = 1e-5;
    const double psi = in.internalToExit(th, np * (1 - d));
    const double thInv = in.exitToInternal(psi, np);
    if (!std::isfinite(psi) || !std::isfinite(thInv)) return n_s;  // cota
    return std::fabs(np * std::sin(thInv) - n_s) / d;
}

DetectorResult simulateInstrumentDetector(const Instrument& in, const Sample& s, double T_sample, double T_prism, int trials, int frames,
                                          const AnalysisOptions& o, unsigned seed) {
    DetectorResult R;
    R.method = edgeMethodName(o.method);
    R.frames = std::max(1, frames);
    const Simulator sim(in);
    const Refractometer rf(in);
    const Conditions c{T_sample, T_prism};
    const double l0 = in.lambda0_um();
    const auto [nlo, nhi] = in.sensorRange(l0, T_prism);
    R.range_n_min = nlo;
    R.range_n_max = nhi;
    R.n_true = s.index(l0, T_sample).real();
    R.edge_true_px = in.indexToPixel(R.n_true, l0, T_prism);
    if (!std::isfinite(R.edge_true_px) || R.edge_true_px < 0 || R.edge_true_px > in.sensor.pixels - 1) {
        char b[160];
        std::snprintf(b, sizeof b, "n = %.5f está fuera del rango del sensor (%.4f–%.4f)", R.n_true, nlo, nhi);
        R.message = b;
        return R;
    }
    R.dn_dpx = in.indexPerPixel(R.n_true, l0, T_prism);
    R.ratio_ideal = sim.idealRatio(s, c);

    // Sin ruido: sesgo del método y anchura del borde.
    std::mt19937_64 rng(seed);
    AcquireOptions limpio;
    limpio.noise = false;
    const Reading r0 = rf.analyze(sim.acquire(s, c, limpio, rng), sim.acquire(AirSample{}, c, limpio, rng), sim.dark(limpio, rng), c, o);
    if (!r0.ok) {
        R.message = r0.message;
        return R;
    }
    R.edge_ideal_px = r0.edge_px;
    R.width_px = r0.width_px;

    // Señal en la meseta clara junto al borde (electrones por lectura) y relación señal/ruido.
    const auto e = sim.electrons(s, c);
    auto media = [&](int a, int b) {
        a = std::clamp(a, 0, in.sensor.pixels);
        b = std::clamp(b, a, in.sensor.pixels);
        double acc = 0;
        for (int i = a; i < b; ++i) acc += e[static_cast<std::size_t>(i)];
        return b > a ? acc / (b - a) : 0.0;
    };
    const int k = static_cast<int>(std::lround(R.edge_true_px));
    R.signal_e = std::max(media(k - 100, k - 30), media(k + 30, k + 100));
    R.snr = R.signal_e / std::sqrt(R.signal_e + in.sensor.read_noise_e * in.sensor.read_noise_e + in.sensor.dark_e);

    // Con ruido: cada ensayo es una medida completa (muestra, referencia y oscuridad promediadas).
    AcquireOptions ruido;
    std::vector<double> px, n, bx;
    for (int t = 0; t < std::max(1, trials); ++t) {
        const Profile P = sim.acquireAveraged(s, c, ruido, R.frames, rng);
        const Profile Ref = sim.acquireAveraged(AirSample{}, c, ruido, R.frames, rng);
        const Profile D = sim.darkAveraged(ruido, R.frames, rng);
        if (t == 0) {
            const Ratio q = normalizeProfile(P, Ref, D, o.min_reference);
            R.ratio_noisy.resize(q.r.size());
            for (std::size_t i = 0; i < q.r.size(); ++i) R.ratio_noisy[i] = q.valid[i] ? q.r[i] : 0.0;
        }
        const Reading r = rf.analyze(P, Ref, D, c, o);
        if (!r.ok) {
            ++R.failures;
            continue;
        }
        px.push_back(r.edge_px);
        n.push_back(r.n_T);
        if (std::isfinite(r.brix)) bx.push_back(r.brix);
    }
    R.trials = std::max(1, trials);
    auto stats = [](const std::vector<double>& v, double& m, double& sd) {
        if (v.empty()) return;
        m = 0;
        for (double x : v) m += x;
        m /= static_cast<double>(v.size());
        double q = 0;
        for (double x : v) q += (x - m) * (x - m);
        sd = v.size() > 1 ? std::sqrt(q / static_cast<double>(v.size() - 1)) : 0.0;
    };
    stats(px, R.edge_mean_px, R.edge_std_px);
    stats(n, R.n_mean, R.n_std);
    if (bx.size() == n.size()) stats(bx, R.brix_mean, R.brix_std);
    R.ok = !px.empty();
    if (!R.ok) R.message = "no se encontró el borde en ningún ensayo";
    return R;
}

}  // namespace ortmk
