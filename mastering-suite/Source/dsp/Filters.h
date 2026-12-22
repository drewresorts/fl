#pragma once
#include "Common.h"

namespace kwad::dsp
{
struct BiquadCoeffs
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

    /** |H|^2 at w radians per sample. */
    double magnitudeSquared (double w) const
    {
        const double p1 = std::sin (w * 0.5) * std::sin (w * 0.5);
        const double p0 = 1.0 - p1, p2 = 4.0 * p0 * p1;
        const auto sq = [] (double x) { return x * x; };
        const double num = sq (b0 + b1 + b2) * p0 + sq (b0 - b1 + b2) * p1 - 4.0 * b0 * b2 * p2;
        const double den = sq (1 + a1 + a2) * p0 + sq (1 - a1 + a2) * p1 - 4.0 * a2 * p2;
        return num / den;
    }

    /** The exact reciprocal filter. Stable, because every design here is minimum phase. */
    BiquadCoeffs inverted() const
    {
        return { 1.0 / b0, a1 / b0, a2 / b0, b1 / b0, b2 / b0 };
    }
};

/** EQ designs that follow the analogue response right up to Nyquist, instead of
    being squashed near the top like the usual bilinear ("cookbook") filters.
    Poles by impulse invariance, zeros by matching the magnitude at DC, at the
    centre frequency and at Nyquist (after M. Vicanek, "Matched Second Order
    Digital Filters", 2016). */
namespace matched
{
    template <typename AnalogMagSq>
    BiquadCoeffs design (double poleW, double poleQ, double matchW, AnalogMagSq&& mag)
    {
        BiquadCoeffs c;
        const double q = 0.5 / poleQ;
        const double r = std::exp (-q * poleW);
        c.a2 = r * r;
        c.a1 = q <= 1.0 ? -2.0 * r * std::cos  (std::sqrt (1.0 - q * q) * poleW)
                        : -2.0 * r * std::cosh (std::sqrt (q * q - 1.0) * poleW);

        const auto sq = [] (double x) { return x * x; };
        const double A0 = sq (1 + c.a1 + c.a2), A1 = sq (1 - c.a1 + c.a2), A2 = -4.0 * c.a2;
        const double p1 = sq (std::sin (matchW * 0.5)), p0 = 1.0 - p1, p2 = 4.0 * p0 * p1;

        const double B0 = A0 * mag (0.0);
        const double B1 = A1 * mag (kPi);
        const double B2 = ((A0 * p0 + A1 * p1 + A2 * p2) * mag (matchW) - B0 * p0 - B1 * p1) / p2;

        const double s0 = std::sqrt (B0), s1 = std::sqrt (B1);
        const double W = 0.5 * (s0 + s1);
        c.b0 = 0.5 * (W + std::sqrt (std::max (0.0, W * W + B2)));
        c.b1 = 0.5 * (s0 - s1);
        c.b2 = -B2 / (4.0 * c.b0);
        return c;
    }

    inline double toW (double freq, double sampleRate)
    {
        return 2.0 * kPi * std::min (freq, sampleRate * 0.46) / sampleRate;
    }

    inline BiquadCoeffs bell (double sampleRate, double freq, double q, double gainDb)
    {
        const double A = std::pow (10.0, std::abs (gainDb) / 40.0), w0 = toW (freq, sampleRate);
        const auto boost = design (w0, A * q, w0, [=] (double w)
        {
            const double x = w / w0, d = (1 - x * x) * (1 - x * x);
            return (d + x * x * A * A / (q * q)) / (d + x * x / (A * A * q * q));
        });
        return gainDb >= 0 ? boost : boost.inverted();
    }

    inline BiquadCoeffs highShelf (double sampleRate, double freq, double q, double gainDb)
    {
        const double A = std::pow (10.0, -std::abs (gainDb) / 40.0), w0 = toW (freq, sampleRate);
        const auto cut = design (std::sqrt (A) * w0, q, w0, [=] (double w)
        {
            const double x2 = (w / w0) * (w / w0), m = A / (q * q) * x2;
            return A * A * ((1 - A * x2) * (1 - A * x2) + m) / ((A - x2) * (A - x2) + m);
        });
        return gainDb <= 0 ? cut : cut.inverted();
    }

    inline BiquadCoeffs lowShelf (double sampleRate, double freq, double q, double gainDb)
    {
        const double A = std::pow (10.0, std::abs (gainDb) / 40.0), w0 = toW (freq, sampleRate);
        const auto boost = design (w0 / std::sqrt (A), q, w0, [=] (double w)
        {
            const double x2 = (w / w0) * (w / w0), m = A / (q * q) * x2;
            return A * A * ((A - x2) * (A - x2) + m) / ((1 - A * x2) * (1 - A * x2) + m);
        });
        return gainDb >= 0 ? boost : boost.inverted();
    }
} // namespace matched

/** Stereo biquad, transposed direct form II, double-precision state.
    New coefficients glide in over one slice. Stepping them instead is audible as
    zipper noise, and any point on the way between two stable filters is stable. */
class StereoBiquad
{
public:
    void set (const BiquadCoeffs& k)   { c = target = k; remaining = 0; }
    void reset()                       { c = target; remaining = 0; z = {}; }

    void glideTo (const BiquadCoeffs& k)
    {
        c = target;
        target = k;
        remaining = kSlice;
        step = { (k.b0 - c.b0) / kSlice, (k.b1 - c.b1) / kSlice, (k.b2 - c.b2) / kSlice,
                 (k.a1 - c.a1) / kSlice, (k.a2 - c.a2) / kSlice };
    }

    void process (double& l, double& r)
    {
        if (remaining > 0)
        {
            if (--remaining == 0)
                c = target;
            else
            {
                c.b0 += step.b0; c.b1 += step.b1; c.b2 += step.b2;
                c.a1 += step.a1; c.a2 += step.a2;
            }
        }
        l = tick (l, 0);
        r = tick (r, 2);
    }

private:
    double tick (double x, size_t i)
    {
        const double y = c.b0 * x + z[i];
        z[i]     = c.b1 * x - c.a1 * y + z[i + 1];
        z[i + 1] = c.b2 * x - c.a2 * y;
        return y;
    }

    BiquadCoeffs c, target, step;
    int remaining = 0;
    std::array<double, 4> z {};
};

/** Trapezoidal state-variable filter: safe to retune while audio runs. */
class Svf
{
public:
    struct Out { double low, band, high; };

    void set (double sampleRate, double freq, double q)
    {
        const double g = std::tan (kPi * std::min (freq, sampleRate * 0.46) / sampleRate);
        k = 1.0 / q;
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    void reset() { s1 = s2 = 0.0; }

    Out process (double x)
    {
        const double v3 = x - s2;
        const double v1 = a1 * s1 + a2 * v3;
        const double v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.0 * v1 - s1;
        s2 = 2.0 * v2 - s2;
        return { v2, v1, x - k * v1 - v2 };
    }

    /** Second-order all-pass: what a Linkwitz-Riley crossover's bands add up to. */
    double allpass (double x) { return x - 2.0 * k * process (x).band; }

private:
    double k = 1, a1 = 0, a2 = 0, a3 = 0, s1 = 0, s2 = 0;
};

/** Three-band 24 dB/oct Linkwitz-Riley splitter for one channel. The low band is
    phase-compensated for the upper crossover, so the bands sum back flat. */
class ThreeBandSplit
{
public:
    void set (double sampleRate, double f1, double f2)
    {
        const double q = std::sqrt (0.5);
        for (auto* f : { &lp1a, &lp1b, &hp1b })      f->set (sampleRate, f1, q);
        for (auto* f : { &lp2a, &lp2b, &hp2b, &ap }) f->set (sampleRate, f2, q);
    }

    void reset()
    {
        for (auto* f : { &lp1a, &lp1b, &hp1b, &lp2a, &lp2b, &hp2b, &ap })
            f->reset();
    }

    std::array<double, 3> process (double x)
    {
        const auto first = lp1a.process (x);
        const double low  = lp1b.process (first.low).low;
        const double rest = hp1b.process (first.high).high;
        const auto second = lp2a.process (rest);
        return { ap.allpass (low), lp2b.process (second.low).low, hp2b.process (second.high).high };
    }

private:
    Svf lp1a, lp1b, hp1b, lp2a, lp2b, hp2b, ap;
};
} // namespace kwad::dsp
