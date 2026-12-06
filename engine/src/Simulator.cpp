#include "ortmk/Simulator.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ortmk {

std::vector<double> gaussianBlur(const std::vector<double>& x, double sigma) {
    if (sigma <= 1e-6 || x.empty()) return x;
    const int r = static_cast<int>(std::ceil(4.0 * sigma));
    std::vector<double> k(2 * r + 1);
    double sum = 0;
    for (int i = -r; i <= r; ++i) sum += k[i + r] = std::exp(-0.5 * i * i / (sigma * sigma));
    for (double& v : k) v /= sum;
    const int n = static_cast<int>(x.size());
    std::vector<double> y(x.size(), 0.0);
    for (int i = 0; i < n; ++i) {
        double acc = 0;
        for (int j = -r; j <= r; ++j) acc += k[j + r] * x[std::clamp(i + j, 0, n - 1)];
        y[i] = acc;
    }
    return y;
}

Simulator::Simulator(Instrument in) : in_(std::move(in)) {
    // Espectro gaussiano de la fuente muestreado en ±1,5 FWHM.
    const int m = std::max(1, in_.source.spectral_samples);
    const double c = in_.source.center_nm, w = in_.source.fwhm_nm;
    const double sig = w / (2.0 * std::sqrt(2.0 * std::log(2.0)));
    double wsum = 0;
    for (int k = 0; k < m; ++k) {
        const double l = (m == 1 || w <= 0) ? c : c - 1.5 * w + 3.0 * w * k / (m - 1);
        const double wt = (m == 1 || w <= 0) ? 1.0 : std::exp(-0.5 * (l - c) * (l - c) / (sig * sig));
        spectrum_.push_back({l * 1e-3, wt});
        wsum += wt;
    }
    for (auto& s : spectrum_) s.weight /= wsum;

    const int S = std::max(1, in_.sensor.subsamples);
    psi_.reserve(static_cast<std::size_t>(in_.sensor.pixels) * S);
    for (int p = 0; p < in_.sensor.pixels; ++p)
        for (int j = 0; j < S; ++j) psi_.push_back(in_.pixelToExitAngle(p - 0.5 + (j + 0.5) / S));

    illumCenter_ = (in_.source.angular_center_deg > 0 ? in_.source.angular_center_deg : in_.prism.beta_deg) * kDeg;
    illumHalf_ = in_.source.angular_halfwidth_deg * kDeg;
    if (illumHalf_ <= 0) {  // automático: cubre lo que ve el sensor con 20 % de margen
        const double np = in_.prismIndex(in_.lambda0_um(), kReferenceT_C);
        const double t1 = in_.exitToInternal(in_.pixelToExitAngle(-0.5), np);
        const double t2 = in_.exitToInternal(in_.pixelToExitAngle(in_.sensor.pixels - 0.5), np);
        illumHalf_ = 0.6 * std::fabs(t2 - t1);
    }

    const AirSample air;
    const auto ref = gaussianBlur(rawIrradiance(air, {}, 0, in_.sensor.pixels), in_.lens.blur_px);
    airNorm_ = *std::max_element(ref.begin(), ref.end());
    if (!(airNorm_ > 0)) throw std::runtime_error("simulador: la iluminación no llega al sensor");
}

double Simulator::illumination(double theta) const {
    const double x = (theta - illumCenter_) / illumHalf_;
    return 1.0 / (1.0 + std::pow(x * x, in_.source.flatness));
}

std::vector<double> Simulator::rawIrradiance(const Sample& s, const Conditions& c, int first, int last) const {
    const int S = std::max(1, in_.sensor.subsamples);
    std::vector<double> out(static_cast<std::size_t>(last - first), 0.0);
    for (const auto& line : spectrum_) {
        const double np = in_.prismIndex(line.lambda_um, c.prism_T_C);
        const std::complex<double> ns = s.index(line.lambda_um, c.sample_T_C);
        for (int p = first; p < last; ++p) {
            double acc = 0;
            for (int j = 0; j < S; ++j) {
                const double psi = psi_[static_cast<std::size_t>(p) * S + j];
                const double phi = std::asin(std::sin(psi) / np);  // ángulo interno en la cara de salida
                const double theta = in_.beta() + phi;
                const auto T = fresnelTransmission(np, 1.0, phi);  // igual en la entrada (simetría)
                const Fresnel R = fresnel(np, ns, theta);
                acc += illumination(theta) * 0.5 * (T[0] * T[0] * R.Rs + T[1] * T[1] * R.Rp);
            }
            out[static_cast<std::size_t>(p - first)] += line.weight * acc / S;
        }
    }
    return out;
}

std::vector<double> Simulator::irradiance(const Sample& s, const Conditions& c) const {
    return irradiance(s, c, 0, in_.sensor.pixels);
}

std::vector<double> Simulator::irradiance(const Sample& s, const Conditions& c, int first, int last) const {
    first = std::clamp(first, 0, in_.sensor.pixels);
    last = std::clamp(last, first, in_.sensor.pixels);
    // Margen para la PSF: se calcula un tramo ampliado y se recorta.
    const int m = static_cast<int>(std::ceil(4.0 * in_.lens.blur_px)) + 1;
    const int a = std::max(0, first - m), b = std::min(in_.sensor.pixels, last + m);
    const auto e = gaussianBlur(rawIrradiance(s, c, a, b), in_.lens.blur_px);
    std::vector<double> out(e.begin() + (first - a), e.begin() + (last - a));
    for (double& v : out) v /= airNorm_;
    return out;
}

std::vector<double> Simulator::idealRatio(const Sample& s, const Conditions& c) const {
    const auto num = irradiance(s, c);
    const auto den = irradiance(AirSample{}, c);
    std::vector<double> r(num.size());
    for (std::size_t i = 0; i < r.size(); ++i) r[i] = den[i] > 1e-12 ? num[i] / den[i] : 0.0;
    return r;
}

Profile Simulator::digitize(const std::vector<double>& e_mean, const AcquireOptions& o, std::mt19937_64& rng) const {
    const auto& sn = in_.sensor;
    const double maxAdu = std::pow(2.0, sn.adc_bits) - 1.0;
    const double gain = sn.full_well_e / maxAdu;  // e⁻/ADU
    std::normal_distribution<double> gauss(0.0, 1.0);
    Profile pr;
    pr.adu.resize(e_mean.size());
    for (std::size_t i = 0; i < e_mean.size(); ++i) {
        double mean = e_mean[i] + (o.dark_subtracted ? 0.0 : sn.dark_e);
        double e = mean;
        if (o.noise) {
            if (mean < 1000) {
                std::poisson_distribution<long> pois(std::max(mean, 0.0));
                e = static_cast<double>(pois(rng));
            } else {
                e = mean + std::sqrt(mean) * gauss(rng);
            }
            e += sn.read_noise_e * gauss(rng);
        }
        e = std::min(e, sn.full_well_e);
        const double adu = o.noise ? std::round(e / gain) : e / gain;
        pr.adu[i] = std::clamp(adu, 0.0, maxAdu);
    }
    return pr;
}

Profile Simulator::acquire(const Sample& s, const Conditions& c, const AcquireOptions& o, std::mt19937_64& rng) const {
    auto e = irradiance(s, c);
    const double scale = in_.sensor.peak_fraction * in_.sensor.full_well_e * o.exposure;
    for (double& v : e) v *= scale;
    return digitize(e, o, rng);
}

Profile Simulator::dark(const AcquireOptions& o, std::mt19937_64& rng) const {
    return digitize(std::vector<double>(in_.sensor.pixels, 0.0), o, rng);
}

std::vector<double> Simulator::electrons(const Sample& s, const Conditions& c, double exposure) const {
    auto e = irradiance(s, c);
    const double scale = in_.sensor.peak_fraction * in_.sensor.full_well_e * exposure;
    for (double& v : e) v *= scale;
    return e;
}

namespace {
Profile average(const std::vector<Profile>& v) {
    Profile m;
    if (v.empty()) return m;
    m.adu.assign(v.front().adu.size(), 0.0);
    for (const auto& p : v)
        for (std::size_t i = 0; i < m.adu.size(); ++i) m.adu[i] += p.adu[i];
    for (double& x : m.adu) x /= static_cast<double>(v.size());
    return m;
}
}  // namespace

Profile Simulator::acquireAveraged(const Sample& s, const Conditions& c, const AcquireOptions& o, int frames, std::mt19937_64& rng) const {
    const auto e = electrons(s, c, o.exposure);
    std::vector<Profile> v;
    for (int k = 0; k < std::max(1, frames); ++k) v.push_back(digitize(e, o, rng));
    return average(v);
}

Profile Simulator::darkAveraged(const AcquireOptions& o, int frames, std::mt19937_64& rng) const {
    const std::vector<double> e(in_.sensor.pixels, 0.0);
    std::vector<Profile> v;
    for (int k = 0; k < std::max(1, frames); ++k) v.push_back(digitize(e, o, rng));
    return average(v);
}

}  // namespace ortmk
