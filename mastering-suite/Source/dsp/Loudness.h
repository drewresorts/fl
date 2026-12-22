#pragma once
#include "Filters.h"

namespace kwad::dsp
{
/** ITU-R BS.1770 / EBU R128 loudness: momentary, short-term, gated integrated and range.
    Integrated loudness is kept as a histogram, so memory and CPU use stay
    constant however long the song runs. */
class LoudnessMeter
{
public:
    static constexpr float silence = -100.0f;

    void prepare (double sr)
    {
        designKWeighting (sr);
        blockLength = std::max (1, (int) std::lround (sr * 0.1));
        reset();
    }

    void reset()
    {
        for (auto& f : filters) f.reset();
        blocks.fill (0.0);
        blockIndex = blocksFilled = samplesInBlock = 0;
        sum = 0.0;
        momentary = shortTerm = silence;
        clearIntegrated();
    }

    /** Starts every reading again, without disturbing the filters. */
    void clearIntegrated()
    {
        gating.clear();
        range.clear();
        integratedBlocks = 0;
        integrated = silence;
        loudnessRange = 0.0f;
        blocksFilled = 0;
        momentary = shortTerm = silence;
    }

    void process (const float* l, const float* r, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            double x = l[i], y = r[i];
            for (auto& f : filters) f.process (x, y);
            sum += x * x + y * y;
            if (++samplesInBlock == blockLength)
                finishBlock();
        }
    }

    float getMomentary() const  { return momentary; }
    float getShortTerm() const  { return shortTerm; }
    float getIntegrated() const { return integrated; }
    float getRange() const      { return loudnessRange; }
    /** Seconds of audio that have counted towards the integrated figure. */
    float getSeconds() const    { return (float) integratedBlocks * 0.1f; }

    static float toLufs (double meanSquare)
    {
        return meanSquare <= 1.0e-10 ? silence : (float) (-0.691 + 10.0 * std::log10 (meanSquare));
    }

private:
    static constexpr int momentaryBlocks = 4, shortBlocks = 30;

    /** 0.1 LU bins from -70 to +10 that also keep the exact energy that fell in each. */
    struct Histogram
    {
        static constexpr int size = 800;
        std::array<uint32_t, size> count {};
        std::array<double, size> energy {};

        void clear() { count.fill (0); energy.fill (0.0); }

        void add (float lufs, double e)
        {
            if (lufs < -70.0f) return;
            const auto i = (size_t) std::min (size - 1, (int) ((lufs + 70.0f) * 10.0f));
            ++count[i];
            energy[i] += e;
        }

        double mean (int from, uint64_t& n) const
        {
            double e = 0;
            n = 0;
            for (int i = std::max (0, from); i < size; ++i) { e += energy[(size_t) i]; n += count[(size_t) i]; }
            return n ? e / (double) n : 0.0;
        }

        static int binFor (float lufs) { return (int) std::ceil ((lufs + 70.0f) * 10.0f - 0.5f); }
    };

    void finishBlock()
    {
        blocks[(size_t) blockIndex] = sum / blockLength;
        blockIndex = (blockIndex + 1) % shortBlocks;
        blocksFilled = std::min (blocksFilled + 1, shortBlocks);
        sum = 0.0;
        samplesInBlock = 0;

        if (blocksFilled >= momentaryBlocks)
        {
            const double m = recent (momentaryBlocks);
            momentary = toLufs (m);
            gating.add (momentary, m);
            if (momentary >= -70.0f) ++integratedBlocks;

            uint64_t n = 0;
            const float ungated = toLufs (gating.mean (0, n));
            integrated = n ? toLufs (gating.mean (Histogram::binFor (ungated - 10.0f), n)) : silence;
        }

        const double s = recent (std::max (1, blocksFilled));
        shortTerm = toLufs (s);
        if (blocksFilled == shortBlocks)
        {
            range.add (shortTerm, s);
            loudnessRange = computeRange();
        }
    }

    double recent (int n) const
    {
        double e = 0;
        for (int i = 1; i <= n; ++i)
            e += blocks[(size_t) ((blockIndex - i + shortBlocks) % shortBlocks)];
        return e / n;
    }

    float computeRange() const
    {
        uint64_t n = 0;
        const float ungated = toLufs (range.mean (0, n));
        const int from = std::max (0, Histogram::binFor (ungated - 20.0f));
        range.mean (from, n);
        if (n < 2) return 0.0f;

        const auto percentile = [&] (double p)
        {
            const auto want = (uint64_t) std::llround (p * (double) (n - 1));
            uint64_t seen = 0;
            for (int i = from; i < Histogram::size; ++i)
                if ((seen += range.count[(size_t) i]) > want)
                    return i;
            return Histogram::size - 1;
        };
        return (float) (percentile (0.95) - percentile (0.10)) * 0.1f;
    }

    void designKWeighting (double sr)
    {
        // The standard lists 48 kHz coefficients; these are the analogue
        // parameters behind them, so every sample rate gets the same curve.
        {
            const double k = std::tan (kPi * 1681.974450955533 / sr), q = 0.7071752369554196;
            const double vh = std::pow (10.0, 3.999843853973347 / 20.0), vb = std::pow (vh, 0.4996667741545416);
            const double a0 = 1.0 + k / q + k * k;
            filters[0].set ({ (vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                              2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 });
        }
        {
            const double k = std::tan (kPi * 38.13547087602444 / sr), q = 0.5003270373238773;
            const double a0 = 1.0 + k / q + k * k;
            filters[1].set ({ 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 });
        }
    }

    std::array<StereoBiquad, 2> filters;
    std::array<double, shortBlocks> blocks {};
    Histogram gating, range;
    int blockLength = 4410, blockIndex = 0, blocksFilled = 0, samplesInBlock = 0;
    int integratedBlocks = 0;
    double sum = 0;
    float momentary = silence, shortTerm = silence, integrated = silence, loudnessRange = 0;
};
} // namespace kwad::dsp
