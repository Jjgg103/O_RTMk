#include "ortmk/Numerics.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ortmk {

BrentResult brentMinimize(const std::function<double(double)>& f, double a, double b, double tol, int maxIter) {
    constexpr double cgold = 0.3819660112501051;
    if (a > b) std::swap(a, b);
    double x = a + cgold * (b - a), w = x, v = x;
    double fx = f(x), fw = fx, fv = fx;
    double d = 0, e = 0;
    BrentResult r;
    for (r.iterations = 0; r.iterations < maxIter; ++r.iterations) {
        const double xm = 0.5 * (a + b);
        const double tol1 = tol * std::fabs(x) + 1e-15, tol2 = 2 * tol1;
        if (std::fabs(x - xm) <= tol2 - 0.5 * (b - a)) break;
        bool golden = true;
        if (std::fabs(e) > tol1) {
            double rr = (x - w) * (fx - fv), q = (x - v) * (fx - fw), p = (x - v) * q - (x - w) * rr;
            q = 2 * (q - rr);
            if (q > 0) p = -p;
            q = std::fabs(q);
            const double etemp = e;
            e = d;
            if (!(std::fabs(p) >= std::fabs(0.5 * q * etemp) || p <= q * (a - x) || p >= q * (b - x))) {
                d = p / q;
                const double u = x + d;
                if (u - a < tol2 || b - u < tol2) d = xm >= x ? tol1 : -tol1;
                golden = false;
            }
        }
        if (golden) {
            e = (x >= xm) ? a - x : b - x;
            d = cgold * e;
        }
        const double u = std::fabs(d) >= tol1 ? x + d : x + (d >= 0 ? tol1 : -tol1);
        const double fu = f(u);
        if (fu <= fx) {
            (u >= x ? a : b) = x;
            v = w; fv = fw;
            w = x; fw = fx;
            x = u; fx = fu;
        } else {
            (u < x ? a : b) = u;
            if (fu <= fw || w == x) {
                v = w; fv = fw;
                w = u; fw = fu;
            } else if (fu <= fv || v == x || v == w) {
                v = u; fv = fu;
            }
        }
    }
    r.x = x;
    r.fx = fx;
    return r;
}

std::vector<double> solveLinear(std::vector<std::vector<double>> A, std::vector<double> b) {
    const std::size_t n = b.size();
    for (std::size_t c = 0; c < n; ++c) {
        std::size_t piv = c;
        for (std::size_t r = c + 1; r < n; ++r)
            if (std::fabs(A[r][c]) > std::fabs(A[piv][c])) piv = r;
        if (std::fabs(A[piv][c]) < 1e-300) throw std::runtime_error("sistema lineal singular");
        std::swap(A[c], A[piv]);
        std::swap(b[c], b[piv]);
        for (std::size_t r = c + 1; r < n; ++r) {
            const double m = A[r][c] / A[c][c];
            for (std::size_t k = c; k < n; ++k) A[r][k] -= m * A[c][k];
            b[r] -= m * b[c];
        }
    }
    std::vector<double> x(n);
    for (std::size_t i = n; i-- > 0;) {
        double s = b[i];
        for (std::size_t k = i + 1; k < n; ++k) s -= A[i][k] * x[k];
        x[i] = s / A[i][i];
    }
    return x;
}

LMResult levenbergMarquardt(const std::function<std::vector<double>(const std::vector<double>&)>& residuals,
                            std::vector<double> x, const std::vector<double>& steps, int maxIter) {
    const std::size_t n = x.size();
    const auto cost = [](const std::vector<double>& r) {
        double s = 0;
        for (double v : r) s += v * v;
        return 0.5 * s;
    };
    const auto jacobian = [&](const std::vector<double>& p) {
        std::vector<std::vector<double>> J;
        for (std::size_t j = 0; j < n; ++j) {
            auto pp = p, pm = p;
            pp[j] += steps[j];
            pm[j] -= steps[j];
            const auto rp = residuals(pp), rm = residuals(pm);
            if (J.empty()) J.assign(rp.size(), std::vector<double>(n));
            for (std::size_t i = 0; i < rp.size(); ++i) J[i][j] = (rp[i] - rm[i]) / (2 * steps[j]);
        }
        return J;
    };
    const auto normal = [&](const std::vector<std::vector<double>>& J) {
        std::vector<std::vector<double>> A(n, std::vector<double>(n, 0.0));
        for (const auto& row : J)
            for (std::size_t a = 0; a < n; ++a)
                for (std::size_t b = 0; b < n; ++b) A[a][b] += row[a] * row[b];
        return A;
    };

    LMResult res;
    auto r = residuals(x);
    double c = cost(r);
    double lambda = 1e-3;
    for (res.iterations = 0; res.iterations < maxIter; ++res.iterations) {
        const auto J = jacobian(x);
        const auto A = normal(J);
        std::vector<double> g(n, 0.0);
        for (std::size_t i = 0; i < J.size(); ++i)
            for (std::size_t a = 0; a < n; ++a) g[a] += J[i][a] * r[i];
        bool improved = false;
        for (int tries = 0; tries < 20; ++tries) {
            auto M = A;
            for (std::size_t a = 0; a < n; ++a) M[a][a] += lambda * std::max(A[a][a], 1e-30);
            std::vector<double> mg(n);
            for (std::size_t a = 0; a < n; ++a) mg[a] = -g[a];
            std::vector<double> dx;
            try {
                dx = solveLinear(M, mg);
            } catch (const std::exception&) {
                lambda *= 10;
                continue;
            }
            auto xn = x;
            for (std::size_t a = 0; a < n; ++a) xn[a] += dx[a];
            const auto rn = residuals(xn);
            const double cn = cost(rn);
            if (std::isfinite(cn) && cn < c) {
                double rel = 0;
                for (std::size_t a = 0; a < n; ++a) rel = std::max(rel, std::fabs(dx[a]) / std::max(steps[a], 1e-300));
                const bool small = rel < 1e-3 || (c - cn) < 1e-14 * c;
                x = xn;
                r = rn;
                c = cn;
                lambda = std::max(lambda / 10, 1e-12);
                improved = true;
                if (small) res.converged = true;
                break;
            }
            lambda *= 10;
        }
        if (!improved) {
            res.converged = true;  // mínimo local: ningún paso mejora
            break;
        }
        if (res.converged) break;
    }
    res.x = x;
    res.cost = c;
    // Covarianza.
    try {
        const auto J = jacobian(x);
        const auto A = normal(J);
        const double dof = static_cast<double>(r.size()) - static_cast<double>(n);
        const double s2 = dof > 0 ? 2 * c / dof : 0.0;
        res.covariance.assign(n, std::vector<double>(n, 0.0));
        for (std::size_t j = 0; j < n; ++j) {
            std::vector<double> e(n, 0.0);
            e[j] = 1;
            const auto col = solveLinear(A, e);
            for (std::size_t i = 0; i < n; ++i) res.covariance[i][j] = col[i] * s2;
        }
    } catch (const std::exception&) {
        res.covariance.clear();
    }
    return res;
}

}  // namespace ortmk
