// Unity Vocal Pro - Peace Audio Labs
// Medidor RMS con la misma balistica que bx_meter, el mismo criterio que usa Peace Monitor:
//  - bloques de 10 ms
//  - promedio de energia de un polo con constante de tiempo ~0.45 s
//  - SIN compensacion de +3 dB (una senoidal a 0 dBFS de pico marca -3 dB RMS)
// Escrito de cero para este proyecto: no comparte codigo con Peace Monitor.
#pragma once

#include <cmath>
#include <algorithm>

namespace uvp
{
/** Escala de lectura de bx_meter (Standard) y Peace Monitor (RMS Calibration por defecto):
    el RMS se muestra +3.0103 dB (onda senoidal = su pico). La medicion es la misma; solo cambia la lectura. */
constexpr float kAesRmsOffsetDb = 3.0103f;

inline float gainToDb (double g, float floorDb = -150.0f) noexcept
{
    return g > 0.0 ? std::max (floorDb, (float) (20.0 * std::log10 (g))) : floorDb;
}

inline float powerToDb (double p, float floorDb = -150.0f) noexcept
{
    return p > 0.0 ? std::max (floorDb, (float) (10.0 * std::log10 (p))) : floorDb;
}

inline float dbToGain (float db) noexcept { return std::pow (10.0f, db * 0.05f); }

class BxRms
{
public:
    static constexpr double kTimeConstant = 0.45; // segundos

    void prepare (double sampleRate, double timeConstant = kTimeConstant) noexcept
    {
        subLength = std::max (1, (int) std::lround (sampleRate * 0.01));
        alpha = 1.0 - std::exp (-((double) subLength / sampleRate) / timeConstant);
        reset();
    }

    void reset() noexcept { energy = 0.0; accum = 0.0; pos = 0; filled = false; }

    inline void push (double x) noexcept
    {
        accum += x * x;
        if (++pos >= subLength)
        {
            const double sub = accum / (double) subLength;
            energy = filled ? energy + alpha * (sub - energy) : sub;
            filled = true;
            accum = 0.0;
            pos = 0;
        }
    }

    float getDb() const noexcept { return filled ? powerToDb (energy) : -150.0f; }
    double getEnergy() const noexcept { return energy; }

private:
    int subLength = 480, pos = 0;
    double alpha = 0.02, energy = 0.0, accum = 0.0;
    bool filled = false;
};

/** Filtro biquad RBJ (paso alto) para medir la energia de agudos de las S. */
class HighPass
{
public:
    void prepare (double sampleRate, double freq, double q = 0.7071) noexcept
    {
        const double w0 = 2.0 * 3.141592653589793 * freq / sampleRate;
        const double cw = std::cos (w0), alphaQ = std::sin (w0) / (2.0 * q);
        const double a0 = 1.0 + alphaQ;
        b0 = (1.0 + cw) * 0.5 / a0; b1 = -(1.0 + cw) / a0; b2 = b0;
        a1 = -2.0 * cw / a0;        a2 = (1.0 - alphaQ) / a0;
        reset();
    }
    void reset() noexcept { z1 = z2 = 0.0; }
    inline double process (double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
private:
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
};
} // namespace uvp
