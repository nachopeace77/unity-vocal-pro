// Unity Vocal Pro - Peace Audio Labs
// Limpieza de sala (tipo NS): resta espectral con una "huella" del ruido.
//  - Huella fija: la aprende el analisis offline (ARA / Transfer) en los silencios de la pista.
//  - Huella adaptativa: en modo Live se sigue el piso de ruido por bandas en tiempo real.
// STFT con ventana raiz de Hann, salto N/4. Latencia = N muestras.
#pragma once

#include <juce_dsp/juce_dsp.h>
#include <vector>
#include <cmath>

namespace uvp
{
class NoiseReducer
{
public:
    static constexpr int kProfileOrder = 10; // la huella offline se mide siempre con N = 1024

    void prepare (int fftOrderIn, double sampleRateIn)
    {
        order = fftOrderIn;
        n = 1 << order;
        hop = n / 4;
        sampleRate = sampleRateIn;
        fft = std::make_unique<juce::dsp::FFT> (order);
        window = makeWindow (n);
        ring.assign ((size_t) n, 0.0f);
        outAcc.assign ((size_t) n, 0.0f);
        fftData.assign ((size_t) n * 2, 0.0f);
        noise.assign ((size_t) n / 2 + 1, 0.0f);
        smoothMag.assign ((size_t) n / 2 + 1, 0.0f);
        gains.assign ((size_t) n / 2 + 1, 1.0f);
        const double framesPerSecond = sampleRate / hop;
        riseFactor = (float) std::pow (10.0, (3.0 / 20.0) / framesPerSecond); // +3 dB/s
        reset();
    }

    void reset() noexcept
    {
        std::fill (ring.begin(), ring.end(), 0.0f);
        std::fill (outAcc.begin(), outAcc.end(), 0.0f);
        std::fill (gains.begin(), gains.end(), 1.0f);
        ringW = 0; outIdx = 0; hopCount = 0;
        if (adaptive) { std::fill (noise.begin(), noise.end(), 0.0f); std::fill (smoothMag.begin(), smoothMag.end(), 0.0f); adaptiveFrames = 0; }
    }

    int getLatency() const noexcept { return n; }

    /** amount 0..1. Con 0 la senal sale intacta (solo retrasada N muestras). */
    void setAmount (float a) noexcept { amount = juce::jlimit (0.0f, 1.0f, a); }
    void setAdaptive (bool a) noexcept { adaptive = a; }

    /** Huella medida con N = 1024 (ver computeProfileFrame). Se adapta a otro N por frecuencia. */
    void setProfile (const std::vector<float>& profile1024)
    {
        if (profile1024.empty()) return;
        const int srcBins = (int) profile1024.size();
        const int dstBins = n / 2 + 1;
        const float scale = (float) n / (float) (1 << kProfileOrder); // la magnitud crece con N
        for (int k = 0; k < dstBins; ++k)
        {
            const double pos = (double) k * (double) (srcBins - 1) / (double) (dstBins - 1);
            const int i0 = juce::jlimit (0, srcBins - 1, (int) pos);
            const int i1 = juce::jmin (srcBins - 1, i0 + 1);
            const float f = (float) (pos - i0);
            noise[(size_t) k] = (profile1024[(size_t) i0] * (1.0f - f) + profile1024[(size_t) i1] * f) * scale;
        }
        adaptive = false;
    }

    inline float processSample (float x) noexcept
    {
        ring[(size_t) ringW] = x;
        ringW = (ringW + 1) & (n - 1);
        const float y = outAcc[(size_t) outIdx];
        outAcc[(size_t) outIdx] = 0.0f;
        outIdx = (outIdx + 1) & (n - 1);
        if (++hopCount == hop) { hopCount = 0; processFrame(); }
        return y;
    }

    /** Magnitud por banda de un bloque de 1024 muestras con la misma ventana del reductor.
        La usa el analisis offline para construir la huella. */
    static void computeProfileFrame (const float* in, std::vector<float>& magOut,
                                     juce::dsp::FFT& fft1024, std::vector<float>& scratch)
    {
        const int size = 1 << kProfileOrder;
        static const std::vector<float> win = makeWindow (size);
        scratch.assign ((size_t) size * 2, 0.0f);
        for (int i = 0; i < size; ++i) scratch[(size_t) i] = in[i] * win[(size_t) i];
        fft1024.performRealOnlyForwardTransform (scratch.data(), true);
        magOut.resize ((size_t) size / 2 + 1);
        for (int k = 0; k <= size / 2; ++k)
        {
            const float re = scratch[(size_t) (2 * k)], im = scratch[(size_t) (2 * k + 1)];
            magOut[(size_t) k] = std::sqrt (re * re + im * im);
        }
    }

private:
    static std::vector<float> makeWindow (int size)
    {
        std::vector<float> w ((size_t) size);
        for (int i = 0; i < size; ++i)
            w[(size_t) i] = (float) std::sqrt (0.5 - 0.5 * std::cos (2.0 * 3.141592653589793 * i / size)); // raiz de Hann periodica
        return w;
    }

    void processFrame() noexcept
    {
        for (int i = 0; i < n; ++i)
            fftData[(size_t) i] = ring[(size_t) ((ringW + i) & (n - 1))] * window[(size_t) i];
        std::fill (fftData.begin() + n, fftData.end(), 0.0f);

        fft->performRealOnlyForwardTransform (fftData.data(), false);

        const int bins = n / 2 + 1;
        const float over = 1.0f + 1.5f * amount;
        const float floorGain = std::pow (10.0f, -18.0f * amount / 20.0f);

        for (int k = 0; k < bins; ++k)
        {
            const float re = fftData[(size_t) (2 * k)], im = fftData[(size_t) (2 * k + 1)];
            const float mag = std::sqrt (re * re + im * im);

            if (adaptive)
            {
                auto& sm = smoothMag[(size_t) k];
                sm = adaptiveFrames == 0 ? mag : 0.85f * sm + 0.15f * mag;
                auto& nz = noise[(size_t) k];
                nz = adaptiveFrames == 0 ? sm : std::min (sm, nz * riseFactor);
            }

            float g = 1.0f;
            if (amount > 0.0f)
            {
                const float target = std::max (floorGain, 1.0f - over * noise[(size_t) k] / (mag + 1.0e-9f));
                g = 0.5f * gains[(size_t) k] + 0.5f * target; // suaviza en el tiempo (menos "ruido musical")
            }
            gains[(size_t) k] = g;
        }
        ++adaptiveFrames;

        // aplica la ganancia en todo el espectro (bandas positivas y su espejo)
        for (int k = 0; k < n; ++k)
        {
            const int b = k <= n / 2 ? k : n - k;
            fftData[(size_t) (2 * k)]     *= gains[(size_t) b];
            fftData[(size_t) (2 * k + 1)] *= gains[(size_t) b];
        }

        fft->performRealOnlyInverseTransform (fftData.data());

        // raiz de Hann x raiz de Hann = Hann; con salto N/4 la suma vale 2 -> normaliza 0.5
        for (int i = 0; i < n; ++i)
            outAcc[(size_t) ((outIdx + i) & (n - 1))] += fftData[(size_t) i] * window[(size_t) i] * 0.5f;
    }

    int order = 10, n = 1024, hop = 256;
    double sampleRate = 48000.0;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, ring, outAcc, fftData, noise, smoothMag, gains;
    int ringW = 0, outIdx = 0, hopCount = 0;
    float amount = 0.0f, riseFactor = 1.0f;
    bool adaptive = true;
    int adaptiveFrames = 0;
};
} // namespace uvp
