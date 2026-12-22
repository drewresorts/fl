#pragma once
#include "Filters.h"

namespace kwad::dsp
{
struct EqParams
{
    bool  on = true;
    float lowCutHz = 10.0f;                       // at the minimum the filter is switched off
    float lowHz = 90.0f,    lowDb = 0.0f;
    float lowMidHz = 300.0f,  lowMidDb = 0.0f,  lowMidQ = 0.8f;
    float highMidHz = 3000.0f, highMidDb = 0.0f, highMidQ = 0.8f;
    float highHz = 10000.0f, highDb = 0.0f;

    static constexpr float lowCutOffHz = 10.0f;
    static constexpr float shelfQ = 0.7071f;
    bool lowCutActive() const { return lowCutHz > lowCutOffHz + 0.05f; }
};

/** Coefficients for the four gain bands; the editor uses this to draw the curve. */
inline std::array<BiquadCoeffs, 4> designEqBands (double sampleRate, const EqParams& p)
{
    return { matched::lowShelf  (sampleRate, p.lowHz,     EqParams::shelfQ, p.lowDb),
             matched::bell      (sampleRate, p.lowMidHz,  p.lowMidQ,        p.lowMidDb),
             matched::bell      (sampleRate, p.highMidHz, p.highMidQ,       p.highMidDb),
             matched::highShelf (sampleRate, p.highHz,    EqParams::shelfQ, p.highDb) };
}

/** Fourth-order Butterworth high-pass, |H| in dB. */
inline float lowCutResponseDb (float freq, float cutoff)
{
    const float r = std::pow (cutoff / std::max (freq, 1.0f), 8.0f);
    return -10.0f * std::log10 (1.0f + r);
}

class Equalizer
{
public:
    void prepare (double sr)
    {
        sampleRate = sr;
        for (auto& s : smooth)
            s.prepare (0.02, sr / kSlice);
        fade.prepare (0.02, sr);
        cutFade.prepare (0.05, sr);
        reset();
    }

    void reset()
    {
        for (auto& s : smooth) s.snap();
        fade.snap();
        cutFade.snap();
        design();
        for (auto& b : bands) b.reset();
        for (auto& c : cut)   c.reset();
    }

    void setParams (const EqParams& p)
    {
        fade.set (p.on);
        cutFade.set (p.lowCutActive());
        if (p.lowCutActive())
            smooth[0].setTarget (std::log (p.lowCutHz));

        const float t[] = { std::log (p.lowHz), p.lowDb,
                            std::log (p.lowMidHz), p.lowMidDb, std::log (p.lowMidQ),
                            std::log (p.highMidHz), p.highMidDb, std::log (p.highMidQ),
                            std::log (p.highHz), p.highDb };
        for (size_t i = 0; i < std::size (t); ++i)
            smooth[i + 1].setTarget (t[i]);
    }

    void updateControl()
    {
        bool moving = false;
        for (auto& s : smooth)
            if (! s.settled()) { s.next(); moving = true; }
        if (moving)
            design();
    }

    void process (float* l, float* r, int n)
    {
        if (fade.idle())
            return;

        for (int i = 0; i < n; ++i)
        {
            double x = l[i], y = r[i];

            const float c = cutFade.next();
            if (c > 0.0f)
            {
                const double hx = cut[1].process (cut[0].process (x).high).high;
                const double hy = cut[3].process (cut[2].process (y).high).high;
                x += c * (hx - x);
                y += c * (hy - y);
            }

            for (auto& b : bands)
                b.process (x, y);

            const float f = fade.next();
            l[i] += f * ((float) x - l[i]);
            r[i] += f * ((float) y - r[i]);
        }
    }

private:
    void design()
    {
        EqParams p;
        p.lowHz     = std::exp (smooth[1].get());  p.lowDb     = smooth[2].get();
        p.lowMidHz  = std::exp (smooth[3].get());  p.lowMidDb  = smooth[4].get();  p.lowMidQ  = std::exp (smooth[5].get());
        p.highMidHz = std::exp (smooth[6].get());  p.highMidDb = smooth[7].get();  p.highMidQ = std::exp (smooth[8].get());
        p.highHz    = std::exp (smooth[9].get());  p.highDb    = smooth[10].get();

        const auto c = designEqBands (sampleRate, p);
        for (size_t i = 0; i < 4; ++i)
            bands[i].glideTo (c[i]);

        const double f = std::max (5.0, (double) std::exp (smooth[0].get()));
        for (size_t i = 0; i < 4; ++i)
            cut[i].set (sampleRate, f, i % 2 == 0 ? 0.54119610 : 1.30656296);
    }

    double sampleRate = 44100.0;
    std::array<Smooth, 11> smooth;
    std::array<StereoBiquad, 4> bands;
    std::array<Svf, 4> cut;
    Fade fade, cutFade;
};
} // namespace kwad::dsp
