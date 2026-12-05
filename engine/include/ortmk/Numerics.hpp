// O_RTMk — utilidades numéricas: minimización 1D de Brent y Levenberg–Marquardt pequeño.
#pragma once

#include <functional>
#include <vector>

namespace ortmk {

struct BrentResult {
    double x = 0, fx = 0;
    int iterations = 0;
};
// Minimiza f en [a, b] (Brent, 1973: sección áurea + interpolación parabólica).
BrentResult brentMinimize(const std::function<double(double)>& f, double a, double b, double tol = 1e-10, int maxIter = 200);

// Resuelve A·x = b (A cuadrada, densa) por eliminación gaussiana con pivoteo parcial.
std::vector<double> solveLinear(std::vector<std::vector<double>> A, std::vector<double> b);

struct LMResult {
    std::vector<double> x;
    double cost = 0;  // ½ Σ r²
    int iterations = 0;
    bool converged = false;
    std::vector<std::vector<double>> covariance;  // (JᵀJ)⁻¹ · σ² (σ² = Σr²/(m − n))
};
// Levenberg–Marquardt con jacobiano numérico (diferencias centrales con pasos «steps»).
LMResult levenbergMarquardt(const std::function<std::vector<double>(const std::vector<double>&)>& residuals,
                            std::vector<double> x0, const std::vector<double>& steps, int maxIter = 50);

}  // namespace ortmk
