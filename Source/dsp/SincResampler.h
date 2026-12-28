#pragma once
// Conversor de frecuencia de muestreo de calidad profesional: sinc con ventana Kaiser, tabla polifasica.
// Se usa cuando el archivo de la voz tiene otra frecuencia que la sesion (p. ej. 44.1 kHz en 48 kHz).
//  - Banda pasante plana hasta 20 kHz (error < -120 dB), rechazo de aliasing > 120 dB.
//  - Al bajar de frecuencia el filtro se estrecha solo (antialias).
// Sin dependencias de JUCE: se puede probar aparte.

#include <cmath>
#include <cstdint>
#include <vector>
#include <algorithm>

namespace uvp
{
class SincResampler
{
public:
    /** srcRate: frecuencia del archivo; dstRate: frecuencia de la sesion. */
    void prepare (double srcRate, double dstRate)
    {
        const double ratio = dstRate / srcRate;
        scale = std::min (1.0, ratio);                     // < 1 al bajar de frecuencia (antialias)
        cutoff = 0.98 * scale;                             // en ciclos por muestra del archivo (x Nyquist)
        half = (int) std::ceil (kZeroCrossings / scale);   // medio largo del filtro, en muestras del archivo
        const int taps = 2 * half;
        table.assign ((size_t) (kPhases + 1) * (size_t) taps, 0.0f);
        const double i0b = besselI0 (kBeta);
        for (int p = 0; p <= kPhases; ++p)
        {
            const double frac = (double) p / kPhases;      // posicion fraccionaria entre muestras
            double sum = 0.0;
            float* row = &table[(size_t) p * (size_t) taps];
            for (int k = 0; k < taps; ++k)
            {
                // tap k corresponde a la muestra (i - half + 1 + k); distancia a la posicion
                const double x = (double) (k - half + 1) - frac;
                const double w = x / (double) half;
                const double win = std::abs (w) >= 1.0 ? 0.0 : besselI0 (kBeta * std::sqrt (1.0 - w * w)) / i0b;
                const double v = cutoff * sinc (cutoff * x) * win;
                row[k] = (float) v;
                sum += v;
            }
            // ganancia exacta en continua
            if (std::abs (sum) > 1.0e-12) for (int k = 0; k < taps; ++k) row[k] = (float) (row[k] / sum);
        }
    }

    /** Muestras del archivo que hacen falta antes y despues de la posicion. */
    int getHalfWidth() const noexcept { return half; }

    /** Valor en la posicion 'pos' (muestras del archivo). x apunta a la muestra 'baseIndex'
        y debe tener datos validos en [floor(pos) - half + 1, floor(pos) + half]. */
    float interpolate (const float* x, int64_t baseIndex, double pos) const noexcept
    {
        const auto i = (int64_t) std::floor (pos);
        const double frac = pos - (double) i;
        const double fp = frac * kPhases;
        const int p = (int) fp;
        const float a = (float) (fp - p);
        const int taps = 2 * half;
        const float* r0 = &table[(size_t) p * (size_t) taps];
        const float* r1 = r0 + taps;
        const float* s = x + (i - half + 1 - baseIndex);
        float acc0 = 0.0f, acc1 = 0.0f;
        for (int k = 0; k < taps; ++k)
        {
            acc0 += s[k] * r0[k];
            acc1 += s[k] * r1[k];
        }
        return acc0 + a * (acc1 - acc0);
    }

private:
    static constexpr int kZeroCrossings = 160;  // largo del filtro (pasos por cero a cada lado)
    static constexpr int kPhases = 2048;        // resolucion de la tabla polifasica
    static constexpr double kBeta = 12.0;       // ventana Kaiser (rechazo ~120 dB)

    static double sinc (double x) noexcept
    {
        if (std::abs (x) < 1.0e-12) return 1.0;
        const double px = 3.14159265358979323846 * x;
        return std::sin (px) / px;
    }
    static double besselI0 (double x) noexcept
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 60; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
            if (term < 1.0e-16 * sum) break;
        }
        return sum;
    }

    double scale = 1.0, cutoff = 0.95;
    int half = kZeroCrossings;
    std::vector<float> table;
};
} // namespace uvp
