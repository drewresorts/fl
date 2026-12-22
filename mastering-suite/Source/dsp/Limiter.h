#pragma once
#include "Oversampler.h"

namespace kwad::dsp
{
struct LimiterParams
{
    bool on = true;
    float gainDb = 0.0f, ceilingDb = -1.0f, releaseMs = 120.0f;
    bool autoRelease = true, truePeak = true;
};

/** Look-ahead brickwall limiter with true-peak (inter-sample) detection.

    The gain each sample needs is held at its minimum across the look-ahead, then
    averaged across that same window. The average is therefore already at or
    below the required gain by the time the peak leaves the delay, so the ceiling
    holds without clipping and without a corner in the gain curve. */
class Limiter
{
public:
    static constexpr double lookaheadSeconds = 0.004;

    static int latencyFor (double sr) { return TruePeakDetector::latency + lookaheadFor (sr); }

    void prepare (double sr)
    {
        sampleRate = sr;
        lookahead = lookaheadFor (sr);
        audio.prepare (TruePeakDetector::latency + lookahead);
        detectorDelay.prepare (TruePeakDetector::latency);

        window = lookahead + 1;
        minValues.assign ((size_t) window + 1, 1.0f);
        minTimes.assign ((size_t) window + 1, 0);

        const int first = window / 2 + 1, second = window + 1 - first;
        boxA.prepare (first);
        boxB.prepare (second);

        fade.prepare (0.02, sr);
        gain.prepare (0.02, sr);
        ceiling.prepare (0.02, sr);
        slowAttack = onePoleCoef (0.3, sr);
        reset();
    }

    void reset()
    {
        audio.reset(); detectorDelay.reset();
        for (auto& u : detector) u.reset();
        head = count = 0; time = 0;
        boxA.reset(); boxB.reset();
        fastDb = slowDb = previousPeak = 0.0f;
        lastGain = 1.0f;
        fade.snap(); gain.snap(); ceiling.snap();
    }

    void setParams (const LimiterParams& p)
    {
        fade.set (p.on);
        gain.setTarget (p.on ? p.gainDb : 0.0f);
        ceiling.setTarget (p.ceilingDb);
        truePeak = p.truePeak;
        autoRelease = p.autoRelease;
        release = onePoleCoef (p.releaseMs * 0.001, sampleRate);
        slowRelease = onePoleCoef (std::max (0.4, p.releaseMs * 0.006), sampleRate);
    }

    void process (float* l, float* r, int n)
    {
        float lowest = 1.0f;

        for (int i = 0; i < n; ++i)
        {
            const float drive = dbToGain (gain.next());
            const float ceil = dbToGain (ceiling.next());
            const float f = fade.next();
            float x = l[i] * drive, y = r[i] * drive;

            if (f == 0.0f)
            {
                audio.process (x, y);
                push (1.0f);
                l[i] = x; r[i] = y;
                fastDb = slowDb = 0.0f;
                continue;
            }

            // A small margin covers the ripple that the moving gain itself adds between samples.
            const float target = truePeak ? ceil * 0.9943f /* -0.05 dB */ : ceil;
            const float peak = measure (x, y);
            const float neededDb = peak > target ? gainToDb (peak / target) : 0.0f;

            fastDb = std::max (neededDb, fastDb + release * (neededDb - fastDb));
            float held = fastDb;
            if (autoRelease)
            {
                slowDb += (neededDb > slowDb ? slowAttack : slowRelease) * (neededDb - slowDb);
                held = std::max (held, slowDb);
            }
            else
                slowDb = 0.0f;

            const float g = push (held > 0.0f ? dbToGain (-held) : 1.0f);
            audio.process (x, y);

            // Safety net only: with settled controls the gain already keeps this idle.
            const float limL = std::clamp (x * g, -ceil, ceil);
            const float limR = std::clamp (y * g, -ceil, ceil);
            l[i] = x + f * (limL - x);
            r[i] = y + f * (limR - y);
            lowest = std::min (lowest, 1.0f + f * (g - 1.0f));
        }

        lastGain = lowest;
    }

    /** Deepest reduction in the last slice, in dB. */
    float reductionDb() const { return -gainToDb (lastGain); }

private:
    static int lookaheadFor (double sr) { return (int) std::lround (lookaheadSeconds * sr); }

    /** Running mean. Starts at unity gain. */
    struct Box
    {
        void prepare (int n) { data.assign ((size_t) n, 1.0f); reset(); }
        void reset()         { std::fill (data.begin(), data.end(), 1.0f); sum = (double) data.size(); pos = 0; }
        float process (float x)
        {
            sum += (double) x - (double) data[pos];
            data[pos] = x;
            if (++pos == data.size()) pos = 0;
            return (float) (sum / (double) data.size());
        }
        std::vector<float> data;
        double sum = 1;
        size_t pos = 0;
    };

    /** Highest level around this instant, on either channel. */
    float measure (float x, float y)
    {
        float dx = x, dy = y;
        const float peak = std::max (detector[0].process (x), detector[1].process (y));
        detectorDelay.process (dx, dy);
        const float sample = std::max (std::abs (dx), std::abs (dy));

        if (! truePeak)
        {
            previousPeak = 0.0f;
            return sample;
        }

        // An inter-sample peak belongs to the samples on both sides of it.
        const float result = std::max ({ peak, previousPeak, sample });
        previousPeak = peak;
        return result;
    }

    /** Sliding minimum over the look-ahead window, then two running means. */
    float push (float g)
    {
        const size_t cap = minValues.size();
        while (count > 0 && minValues[(head + count - 1) % cap] >= g)
            --count;
        minValues[(head + count) % cap] = g;
        minTimes[(head + count) % cap] = time;
        ++count;
        if (time - minTimes[head] >= (uint64_t) window)
        {
            head = (head + 1) % cap;
            --count;
        }
        ++time;
        return boxB.process (boxA.process (minValues[head]));
    }

    double sampleRate = 44100.0;
    int lookahead = 0, window = 1;
    StereoDelay audio, detectorDelay;
    std::array<TruePeakDetector, 2> detector;
    std::vector<float> minValues;
    std::vector<uint64_t> minTimes;
    size_t head = 0, count = 0;
    uint64_t time = 0;
    Box boxA, boxB;
    Fade fade;
    Smooth gain, ceiling;
    float release = 1, slowAttack = 1, slowRelease = 1;
    float fastDb = 0, slowDb = 0, previousPeak = 0, lastGain = 1;
    bool truePeak = true, autoRelease = true;
};
} // namespace kwad::dsp
