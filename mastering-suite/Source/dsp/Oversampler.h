#pragma once
#include "Common.h"

namespace kwad::dsp
{
/** The FIR behind the 4x oversampling: a Kaiser-windowed sinc,
    stored as one coefficient list per phase. */
class PolyphaseFir
{
public:
    static constexpr int factor = 4;
    static constexpr int taps = 64;              // per phase
    static constexpr int length = factor * taps + 1;

    /** For audio: 80 dB of stop-band rejection keeps images and aliases out. */
    static const PolyphaseFir& audio()    { static const PolyphaseFir f (80.0); return f; }

    /** For peak detection: gives up rejection, which a meter does not need, for a
        steeper edge, so content just below Nyquist is read at nearly full level. */
    static const PolyphaseFir& metering() { static const PolyphaseFir f (40.0); return f; }

    /** phase[p][k] is h[4k + p]; the odd final tap of phase 0 sits at k == taps. */
    alignas (32) std::array<std::array<float, taps + 8>, factor> phase {};
    alignas (32) std::array<float, length + 7> full {};

private:
    static double besselI0 (double x)
    {
        double sum = 1, term = 1;
        for (int k = 1; k < 40; ++k)
        {
            term *= (x * 0.5 / k) * (x * 0.5 / k);
            sum += term;
        }
        return sum;
    }

    explicit PolyphaseFir (double rejectionDb)
    {
        const double beta = rejectionDb > 50.0 ? 0.1102 * (rejectionDb - 8.7)
                                               : 0.5842 * std::pow (rejectionDb - 21.0, 0.4) + 0.07886 * (rejectionDb - 21.0);
        constexpr int mid = (length - 1) / 2;
        std::array<double, length> h {};
        double sum = 0;

        for (int n = 0; n < length; ++n)
        {
            const double t = (n - mid) / (double) factor, r = (n - mid) / (double) mid;
            const double sinc = n == mid ? 1.0 : std::sin (kPi * t) / (kPi * t);
            h[(size_t) n] = sinc * besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / besselI0 (beta);
            sum += h[(size_t) n];
        }

        for (int n = 0; n < length; ++n)
        {
            const double v = h[(size_t) n] / sum;
            full[(size_t) n] = (float) v;
            phase[(size_t) (n % factor)][(size_t) (n / factor)] = (float) (v * factor);
        }
    }
};

/** Dot product with independent lanes, so compilers vectorise it without fast-math. */
template <int N>
inline float dot (const float* a, const float* b)
{
    static_assert (N % 8 == 0);
    std::array<float, 8> lane {};
    for (int i = 0; i < N; i += 8)
        for (int j = 0; j < 8; ++j)
            lane[(size_t) j] += a[i + j] * b[i + j];
    return (lane[0] + lane[4]) + (lane[1] + lane[5]) + (lane[2] + lane[6]) + (lane[3] + lane[7]);
}

/** History buffer readable as one contiguous newest-first run. */
template <int N>
class History
{
public:
    void reset() { data.fill (0.0f); pos = N; }

    const float* push (float x)
    {
        pos = pos == 0 ? N - 1 : pos - 1;
        data[(size_t) pos] = data[(size_t) (pos + N)] = x;
        return data.data() + pos;
    }

private:
    std::array<float, 2 * (size_t) N> data {};
    int pos = N;
};

/** 1 sample in, 4 out. Delay: taps/2 input samples. */
class Upsampler
{
public:
    static constexpr int latency = PolyphaseFir::taps / 2;

    explicit Upsampler (const PolyphaseFir& fir = PolyphaseFir::audio()) : f (fir) {}

    void reset() { history.reset(); }

    std::array<float, 4> process (float x)
    {
        const float* h = history.push (x);
        return { dot<window> (h, f.phase[0].data()), dot<window> (h, f.phase[1].data()),
                 dot<window> (h, f.phase[2].data()), dot<window> (h, f.phase[3].data()) };
    }

private:
    static constexpr int window = PolyphaseFir::taps + 8;
    const PolyphaseFir& f;
    History<window> history;
};

/** Reads inter-sample peaks: 4x oversampling, plus a parabola through each local
    maximum. The parabola matters: on its own a 4x grid can miss the top of a
    high-frequency peak by more than half a dB. */
class TruePeakDetector
{
public:
    static constexpr int latency = Upsampler::latency;

    void reset() { up.reset(); a = b = 0.0f; }

    /** The highest level reached during the latest input sample. */
    float process (float x)
    {
        float peak = 0.0f;
        for (float c : up.process (x))
        {
            const float top = std::abs (b);
            peak = std::max ({ peak, top, std::abs (c) });

            const float sign = b < 0.0f ? -1.0f : 1.0f, before = a * sign, after = c * sign;
            const float bend = 2.0f * top - before - after;
            if (top >= before && top >= after && bend > 0.0f)
                peak = std::max (peak, top + (before - after) * (before - after) / (8.0f * bend));

            a = b;
            b = c;
        }
        return peak;
    }

private:
    Upsampler up { PolyphaseFir::metering() };
    float a = 0.0f, b = 0.0f;
};

/** 4 samples in, 1 out. Delay: taps/2 output samples. */
class Downsampler
{
public:
    static constexpr int latency = PolyphaseFir::taps / 2;

    void reset() { history.reset(); }

    float process (const std::array<float, 4>& x)
    {
        const float* h = history.push (x[0]);   // evaluated on phase 0, so up + down is a whole-sample delay
        const float y = dot<window> (h, PolyphaseFir::audio().full.data());
        history.push (x[1]);
        history.push (x[2]);
        history.push (x[3]);
        return y;
    }

private:
    static constexpr int window = PolyphaseFir::length + 7;
    History<window> history;
};
} // namespace kwad::dsp
