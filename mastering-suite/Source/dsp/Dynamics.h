#pragma once
#include "Filters.h"

namespace kwad::dsp
{
struct CompParams
{
    float thresholdDb = -18.0f, ratio = 2.0f, attackMs = 10.0f, releaseMs = 120.0f;
    bool  autoRelease = false;
};

/** Stereo-linked gain computer: level detector, soft knee and ballistics.
    A sine whose peak is at 0 dBFS reads as 0 dB. */
class GainComputer
{
public:
    static constexpr float kneeDb = 6.0f;

    void prepare (double sr, double detectorSeconds)
    {
        rate = sr;
        detector = onePoleCoef (detectorSeconds, sr);
        slowAttack = onePoleCoef (0.25, sr);
        slowRelease = onePoleCoef (1.2, sr);
        autoFast = onePoleCoef (0.08, sr);
        reset();
    }

    void reset() { power = fast = slow = smoothed = 0.0f; }

    void set (const CompParams& p)
    {
        threshold = p.thresholdDb;
        slope = 1.0f - 1.0f / std::max (1.0f, p.ratio);
        attack = onePoleCoef (p.attackMs * 0.001, rate);
        release = onePoleCoef (p.releaseMs * 0.001, rate);
        autoRelease = p.autoRelease;
    }

    static float curve (float levelDb, float threshold, float slope)
    {
        const float over = levelDb - threshold;
        if (over <= -0.5f * kneeDb) return 0.0f;
        if (over >=  0.5f * kneeDb) return slope * over;
        const float k = over + 0.5f * kneeDb;
        return slope * k * k / (2.0f * kneeDb);
    }

    /** Feeds one detector sample; returns gain reduction in dB (0 or more). */
    float process (float l, float r)
    {
        power += detector * (l * l + r * r - power);
        const float wanted = curve (powerToDb (power), threshold, slope);

        float held;
        if (autoRelease)
        {
            // Short peaks recover quickly; sustained reduction lets go slowly.
            fast = std::max (wanted, fast + autoFast * (wanted - fast));
            slow += (wanted > slow ? slowAttack : slowRelease) * (wanted - slow);
            held = std::max (fast, slow);
        }
        else
        {
            fast = std::max (wanted, fast + release * (wanted - fast));
            slow = 0.0f;
            held = fast;
        }

        smoothed += attack * (held - smoothed);
        return smoothed;
    }

    float reductionDb() const { return smoothed; }

private:
    double rate = 44100.0;
    float detector = 1, attack = 1, release = 1, slowAttack = 1, slowRelease = 1, autoFast = 1;
    float threshold = 0, slope = 0;
    bool autoRelease = false;
    float power = 0, fast = 0, slow = 0, smoothed = 0;
};

struct GlueParams
{
    bool on = false;
    CompParams comp { -18.0f, 2.0f, 30.0f, 150.0f, true };
    float sidechainHz = 90.0f, makeupDb = 0.0f, mix = 1.0f;
};

/** Bus compressor: one gain for the whole mix, with the bass kept out of the detector. */
class GlueCompressor
{
public:
    void prepare (double sr)
    {
        sampleRate = sr;
        gc.prepare (sr, 0.005);
        fade.prepare (0.02, sr);
        makeup.prepare (0.02, sr);
        mix.prepare (0.02, sr);
        reset();
    }

    void reset()
    {
        gc.reset();
        for (auto& f : sidechain) f.reset();
        fade.snap(); makeup.snap(); mix.snap();
    }

    void setParams (const GlueParams& p)
    {
        fade.set (p.on);
        gc.set (p.comp);
        makeup.setTarget (p.makeupDb);
        mix.setTarget (p.mix);
        for (auto& f : sidechain)
            f.set (sampleRate, p.sidechainHz, 0.7071);
    }

    void process (float* l, float* r, int n)
    {
        if (fade.idle())
        {
            gc.reset();
            return;
        }

        for (int i = 0; i < n; ++i)
        {
            const float gr = gc.process ((float) sidechain[0].process (l[i]).high,
                                         (float) sidechain[1].process (r[i]).high);
            const float wet = dbToGain (makeup.next() - gr);
            const float g = 1.0f + fade.next() * mix.next() * (wet - 1.0f);
            l[i] *= g;
            r[i] *= g;
        }
    }

    float reductionDb() const { return gc.reductionDb(); }

private:
    double sampleRate = 44100.0;
    GainComputer gc;
    std::array<Svf, 2> sidechain;
    Fade fade;
    Smooth makeup, mix;
};

struct BandParams
{
    CompParams comp;
    float gainDb = 0.0f;
    float width = 1.0f;      // 0 = mono, 1 = unchanged, 2 = double side level
};

struct MultibandParams
{
    bool dynamicsOn = false, imageOn = false;
    float lowCrossHz = 120.0f, highCrossHz = 4000.0f;
    std::array<BandParams, 3> bands;
    int solo = -1;           // band to listen to on its own, or -1
};

/** Three-band compressor and stereo imager sharing one crossover, so using both
    costs a single pass of crossover phase shift. */
class Multiband
{
public:
    void prepare (double sr)
    {
        sampleRate = sr;
        const double detector[] = { 0.012, 0.006, 0.003 };
        for (size_t b = 0; b < 3; ++b)
        {
            comp[b].prepare (sr, detector[b]);
            gain[b].prepare (0.02, sr);
            width[b].prepare (0.02, sr);
            audible[b].prepare (0.01, sr);
        }
        cross[0].prepare (0.03, sr / kSlice);
        cross[1].prepare (0.03, sr / kSlice);
        fade.prepare (0.02, sr);
        dynFade.prepare (0.02, sr);
        reset();
    }

    void reset()
    {
        for (auto& c : comp)    c.reset();
        for (auto& s : split)   s.reset();
        for (auto& g : gain)    g.snap();
        for (auto& w : width)   w.snap();
        for (auto& a : audible) a.snap();
        for (auto& c : cross)   c.snap();
        fade.snap(); dynFade.snap();
        retune();
    }

    void setParams (const MultibandParams& p)
    {
        fade.set (p.dynamicsOn || p.imageOn || p.solo >= 0);
        dynFade.set (p.dynamicsOn);
        cross[0].setTarget (std::log (p.lowCrossHz));
        cross[1].setTarget (std::log (std::max (p.highCrossHz, p.lowCrossHz * 2.0f)));
        for (size_t b = 0; b < 3; ++b)
        {
            comp[b].set (p.bands[b].comp);
            gain[b].setTarget (p.bands[b].gainDb);
            width[b].setTarget (p.imageOn ? p.bands[b].width : 1.0f);
            audible[b].set (p.solo < 0 || p.solo == (int) b);
        }
    }

    void updateControl()
    {
        if (cross[0].settled() && cross[1].settled())
            return;
        cross[0].next();
        cross[1].next();
        retune();
    }

    void process (float* l, float* r, int n)
    {
        if (fade.idle())
        {
            for (auto& c : comp) c.reset();
            return;
        }

        for (int i = 0; i < n; ++i)
        {
            const auto bl = split[0].process (l[i]), br = split[1].process (r[i]);
            const float dyn = dynFade.next();
            float outL = 0, outR = 0;

            for (size_t b = 0; b < 3; ++b)
            {
                const float x = (float) bl[b], y = (float) br[b];
                const float gr = comp[b].process (x, y);
                const float g = audible[b].next() * dbToGain (dyn * (gain[b].next() - gr));
                const float mid = 0.5f * (x + y), side = 0.5f * (x - y) * width[b].next();
                outL += g * (mid + side);
                outR += g * (mid - side);
            }

            const float f = fade.next();
            l[i] += f * (outL - l[i]);
            r[i] += f * (outR - r[i]);
        }

        if (dynFade.get() == 0.0f)
            for (auto& c : comp) c.reset();
    }

    float reductionDb (int band) const { return comp[(size_t) band].reductionDb(); }

private:
    void retune()
    {
        for (auto& s : split)
            s.set (sampleRate, std::exp (cross[0].get()), std::exp (cross[1].get()));
    }

    double sampleRate = 44100.0;
    std::array<ThreeBandSplit, 2> split;
    std::array<GainComputer, 3> comp;
    std::array<Smooth, 3> gain, width;
    std::array<Fade, 3> audible;
    std::array<Smooth, 2> cross;
    Fade fade, dynFade;
};
} // namespace kwad::dsp
