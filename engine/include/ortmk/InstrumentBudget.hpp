// O_RTMk — presupuesto de incertidumbre del instrumento de referencia (M3: LED + filtro a 589,3 nm,
// prisma N-SF11, lente y sensor de línea, montura termostatada).
//
// Monte Carlo de lo que el motor simula (ruido del sensor y calibración con patrones de un
// instrumento con errores de fabricación) más los términos de temperatura, longitud de onda y
// prisma, combinados como en la GUM.
#pragma once

#include <string>
#include <vector>

#include "ortmk/Analysis.hpp"
#include "ortmk/Instrument.hpp"
#include "ortmk/LaserOptics.hpp"  // UncertaintyBudget, UncertaintyItem
#include "ortmk/Sample.hpp"

namespace ortmk {

struct InstrumentBudgetOptions {
    double T_C = 20.0;                 // temperatura de medida (consigna de la montura)
    double thermometer_C = 0.1;        // exactitud del sensor de temperatura (Pt100 1/3 DIN), rectangular
    double gradient_C = 0.1;           // sensor–cara de medida en la montura termostatada, rectangular
    double prism_offset_C = 0.1;       // prisma–sensor, rectangular
    double wavelength_tol_nm = 2.0;    // tolerancia de la longitud de onda central del filtro
    double prism_dndT_prior = 5e-6;    // cota de |dn/dT| del prisma si el catálogo no tiene datos térmicos del vidrio
    double dispersion_prior = 0.20;    // dispersión de la muestra ≠ agua (fracción), si el modelo no la distingue
    double atc_prior = 0.10;           // coeficiente térmico de la muestra ≠ agua (fracción), si T ≠ 20 °C
    std::vector<std::string> standards = {"agua", "sacarosa:40", "n:1.51"};
    // Errores de fabricación (desviación típica) que la calibración tiene que corregir.
    double error_p0_px = 2.5, error_beta_deg = 0.03, error_focal_rel = 0.003;
    int calibrations = 12;             // instrumentos simulados con errores distintos
    int repeats = 30;                  // medidas repetidas de la muestra
    unsigned seed = 2026;
    AnalysisOptions analysis{EdgeMethod::Model};
};

// Sensor de línea del instrumento de luz reflejada (M3): Monte Carlo del borde y del índice. Cada ensayo
// promedia «frames» lecturas de la muestra, de la referencia (prisma seco) y de la oscuridad, normaliza y
// busca el borde con el método elegido; con «modelo» ajusta el modelo físico completo al cociente.
DetectorResult simulateInstrumentDetector(const Instrument& in, const Sample& s, double T_sample, double T_prism, int trials = 100,
                                          int frames = 16, const AnalysisOptions& o = AnalysisOptions{EdgeMethod::Model},
                                          unsigned seed = 12345);

UncertaintyBudget instrumentUncertaintyBudget(const Instrument& nominal, const Sample& s, const InstrumentBudgetOptions& o = {});

}  // namespace ortmk
