// O_RTMk — presión: índice del aire fuera de las condiciones estándar, compresibilidad de la muestra
// y sus términos en el presupuesto de incertidumbre.
//
// Dos efectos distintos:
//  · Aire. Los índices del motor son relativos al aire estándar. Si el aire de la sala tiene otra
//    presión o temperatura, cambia el índice relativo del prisma, y con él la refracción en la cara de
//    salida: la lectura se desplaza c_aire·Δn_aire, con c_aire = n_p·cos θ·tan φ (θ ángulo crítico,
//    φ = θ − β en la cara de salida). En el M3 la salida es casi normal y c_aire ≈ 0,1. El ángulo
//    crítico no cambia (sin θc = n_muestra/n_prisma, cociente de índices absolutos).
//  · Muestra. Comprimir el líquido sube su índice: dn/dP = (n² − 1)(n² + 2)/(6n)·κ_T
//    (Lorentz–Lorenz), del orden de 1,7·10⁻¹⁰ /Pa en el agua (1,7·10⁻⁵ por bar).
// En una celda abierta la muestra está a la presión de la sala y los dos efectos son pequeños
// (décimas de 10⁻⁶ por cada 10 hPa); en una celda cerrada la presión puede subir bares al calentarse
// el líquido, y entonces sí hay que medirla.
#pragma once

#include <string>

#include "ortmk/LaserOptics.hpp"  // UncertaintyBudget
#include "ortmk/Sample.hpp"

namespace ortmk {

inline constexpr double kStandardPressure_Pa = 101325.0;

// Índice absoluto del aire a T (°C) y P (Pa): el de Ciddor estándar (15 °C, 101 325 Pa) escalado con
// la densidad de un gas ideal. Válido para variaciones de sala (±50 hPa, ±15 °C) a 10⁻⁸.
double airIndexAt(double lambda_um, double T_C, double P_Pa);
// d n_aire / dP (1/Pa) y d n_aire / dT (1/K) en esas condiciones.
double airIndexdP(double lambda_um, double T_C, double P_Pa);
double airIndexdT(double lambda_um, double T_C, double P_Pa);

// Compresibilidad isoterma κ_T (1/Pa) a 20 °C, aproximada: agua 4,59·10⁻¹⁰; disoluciones por fracción en
// masa con la del soluto (etanol 1,12·10⁻⁹, glicerina 2,1·10⁻¹⁰, azúcares y miel 2,5·10⁻¹⁰, sales menor
// que el agua, aceites 6·10⁻¹⁰).
double liquidCompressibility(const Sample& s);
// dn/dP (1/Pa) por Lorentz–Lorenz.
double indexPressureCoefficient(double n, double kappa_T);

// Altitud → presión media (atmósfera estándar ISA), Pa. Bogotá (2600 m) ≈ 74 kPa.
double pressureAtAltitude(double altitude_m);

struct PressureOptions {
    // Aire de la sala entre la calibración y la medida (sin sensor: lo que puede cambiar).
    double air_change_hPa = 10.0;     // presión: un día con cambio de tiempo
    double air_change_C = 3.0;        // temperatura del aire junto a la óptica
    // Sensor ambiental (BME280 o parecido): si está, se corrige y queda su exactitud relativa.
    bool barometer = false;
    double barometer_hPa = 0.12;      // BME280: exactitud relativa ±0,12 hPa
    double barometer_C = 0.5;         // temperatura del aire junto a la óptica
    // c_aire: desplazamiento de la lectura por unidad de Δn_aire (calcúlelo con airCoupling).
    double air_coupling = 1.0;
    std::string air_coupling_note = "cota: lectura relativa al aire de la sala";
    // Celda cerrada (M3 ultra): la muestra no está a la presión de la sala.
    bool sealed = false;
    double sample_gauge_hPa = 0.0;    // sobrepresión típica de la muestra durante la medida
    bool sample_sensor = false;       // sensor de presión de la muestra (piezorresistivo)
    double sample_sensor_hPa = 5.0;   // exactitud del sensor de la muestra
};

// Añade al presupuesto los términos de presión: aire (presión y temperatura) y muestra (compresibilidad).
void addPressureItems(UncertaintyBudget& b, const Sample& s, double n_sample, const PressureOptions& o);

}  // namespace ortmk
