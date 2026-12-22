#pragma once
#include "Dynamics.h"
#include "Equalizer.h"
#include "Limiter.h"
#include "Loudness.h"
#include "Saturator.h"

#include <atomic>

namespace kwad::dsp
{
struct EngineParams
{
    float inputDb = 0.0f;
    EqParams eq;
    GlueParams glue;
    MultibandParams multiband;
    SaturatorParams saturator;
    LimiterParams limiter;
    int ditherBits = 0;            // 0 = off, otherwise 16 or 24
    bool bypass = false;
    bool gainMatch = false;        // monitoring aid: play the master at the loudness of the input
};

/** Written by the audio thread, read by the editor. */
struct Telemetry
{
    std::atomic<float> inPeakL { 0 }, inPeakR { 0 }, outPeakL { 0 }, outPeakR { 0 };   // max since last read
    std::atomic<float> truePeak { 0 };                                                 // max since reset, linear
    std::atomic<float> momentary { -100 }, shortTerm { -100 }, integrated { -100 }, range { 0 };
    std::atomic<float> glueGr { 0 }, limiterGr { 0 };
    std::array<std::atomic<float>, 3> bandGr {};
    std::atomic<float> correlation { 1 };
    std::atomic<float> matchDb { 0 };
    std::atomic<float> learnSeconds { 0 }, learnLufs { -100 };
};

/** The whole mastering chain:
    input trim > EQ > glue > multiband + image > saturator > limiter > monitor > dither. */
class Engine
{
public:
    void prepare (double sr, const EngineParams& p)
    {
        sampleRate = sr;
        input.prepare (0.02, sr);
        eq.prepare (sr);
        glue.prepare (sr);
        multiband.prepare (sr);
        saturator.prepare (sr);
        limiter.prepare (sr);
        latency = Saturator::latency + Limiter::latencyFor (sr);
        dry.prepare (latency);
        bypass.prepare (0.02, sr);
        match.prepare (1.5, sr / kSlice);
        matchFast.prepare (0.05, sr);
        for (auto* m : { &dryMeter, &wetMeter, &outMeter, &learnMeter })
            m->prepare (sr);
        correlationCoef = onePoleCoef (0.3, sr);
        reset (p);
    }

    void reset (const EngineParams& p)
    {
        setParams (p);
        input.snap();
        eq.reset(); glue.reset(); multiband.reset(); saturator.reset(); limiter.reset();
        dry.reset();
        bypass.snap();
        match.snap (0.0f);
        matchFast.snap (1.0f);
        for (auto& u : peakUp) u.reset();
        for (auto* m : { &dryMeter, &wetMeter, &outMeter, &learnMeter })
            m->reset();
        corrLR = corrLL = corrRR = 0.0f;
        slicePos = 0;
        truePeak = 0.0f;
        telemetry.truePeak = 0.0f;
    }

    int getLatency() const { return latency; }

    void setParams (const EngineParams& p)
    {
        input.setTarget (p.inputDb);
        eq.setParams (p.eq);
        glue.setParams (p.glue);
        multiband.setParams (p.multiband);
        saturator.setParams (p.saturator);
        limiter.setParams (p.limiter);
        bypass.set (p.bypass);
        gainMatch = p.gainMatch;
        ditherBits = p.bypass ? 0 : p.ditherBits;
    }

    /** In place, any block length. */
    void process (float* l, float* r, int n)
    {
        if (resetMetersFlag.exchange (false))
        {
            outMeter.clearIntegrated();
            truePeak = 0.0f;
        }
        if (learnRestartFlag.exchange (false))
            learnMeter.reset();

        while (n > 0)
        {
            const int m = std::min (n, kSlice - slicePos);
            if (slicePos == 0)
            {
                eq.updateControl();
                multiband.updateControl();
                updateMatch();
            }
            slice (l, r, m);
            slicePos = (slicePos + m) % kSlice;
            l += m; r += m; n -= m;
        }

        publish();
    }

    // Safe to call from any thread.
    void resetMeters()  { resetMetersFlag = true; }
    void restartLearn() { learnRestartFlag = true; }

    Telemetry telemetry;

    /** Optional taps for the analyser and vectorscope. */
    struct Tap
    {
        virtual ~Tap() = default;
        virtual void preChain (const float* l, const float* r, int n) = 0;
        virtual void postChain (const float* l, const float* r, int n) = 0;
    };
    Tap* tap = nullptr;

private:
    void slice (float* l, float* r, int n)
    {
        std::array<float, kSlice> dl, dr;
        float inL = 0, inR = 0;

        for (int i = 0; i < n; ++i)
        {
            // One bad sample from another plugin would otherwise stick in the filters for good.
            if (! std::isfinite (l[i]) || std::abs (l[i]) > 1.0e6f) l[i] = 0.0f;
            if (! std::isfinite (r[i]) || std::abs (r[i]) > 1.0e6f) r[i] = 0.0f;

            inL = std::max (inL, std::abs (l[i]));
            inR = std::max (inR, std::abs (r[i]));
            dl[(size_t) i] = l[i];
            dr[(size_t) i] = r[i];
            dry.process (dl[(size_t) i], dr[(size_t) i]);

            const float g = dbToGain (input.next());
            l[i] *= g;
            r[i] *= g;
        }

        raise (telemetry.inPeakL, inL);
        raise (telemetry.inPeakR, inR);
        if (tap != nullptr) tap->preChain (l, r, n);

        eq.process (l, r, n);
        glue.process (l, r, n);
        multiband.process (l, r, n);
        saturator.process (l, r, n);
        limiter.process (l, r, n);

        dryMeter.process (dl.data(), dr.data(), n);
        wetMeter.process (l, r, n);
        learnMeter.process (l, r, n);

        for (int i = 0; i < n; ++i)
        {
            const float b = bypass.next(), g = matchFast.next() * (1.0f - b);
            l[i] = l[i] * g + dl[(size_t) i] * b;
            r[i] = r[i] * g + dr[(size_t) i] * b;
        }

        meterOutput (l, r, n);
        if (tap != nullptr) tap->postChain (l, r, n);
        if (ditherBits > 0) dither (l, r, n);
    }

    void updateMatch()
    {
        const float d = dryMeter.getShortTerm(), w = wetMeter.getShortTerm();
        if (d > -60.0f && w > -60.0f)
            match.setTarget (std::clamp (d - w, -30.0f, 0.0f));   // only ever turns down
        match.next();
        matchFast.setTarget (gainMatch ? dbToGain (match.get()) : 1.0f);
    }

    void meterOutput (const float* l, const float* r, int n)
    {
        float pl = 0, pr = 0;
        for (int i = 0; i < n; ++i)
        {
            pl = std::max (pl, std::abs (l[i]));
            pr = std::max (pr, std::abs (r[i]));
            truePeak = std::max ({ truePeak, peakUp[0].process (l[i]), peakUp[1].process (r[i]) });
            corrLR += correlationCoef * (l[i] * r[i] - corrLR);
            corrLL += correlationCoef * (l[i] * l[i] - corrLL);
            corrRR += correlationCoef * (r[i] * r[i] - corrRR);
        }
        truePeak = std::max ({ truePeak, pl, pr });
        raise (telemetry.outPeakL, pl);
        raise (telemetry.outPeakR, pr);
        outMeter.process (l, r, n);
    }

    /** Quantises to the export bit depth with triangular dither. */
    void dither (float* l, float* r, int n)
    {
        const double steps = std::ldexp (1.0, ditherBits - 1);
        const auto quantise = [&] (float x)
        {
            const double noise = random() - random();
            return (float) (std::clamp (std::floor (x * steps + noise + 0.5), -steps, steps - 1.0) / steps);
        };
        for (int i = 0; i < n; ++i)
        {
            l[i] = quantise (l[i]);
            r[i] = quantise (r[i]);
        }
    }

    double random()
    {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        return seed * (1.0 / 4294967296.0);
    }

    static void raise (std::atomic<float>& a, float v)
    {
        float old = a.load (std::memory_order_relaxed);
        while (v > old && ! a.compare_exchange_weak (old, v, std::memory_order_relaxed)) {}
    }

    void publish()
    {
        constexpr auto relaxed = std::memory_order_relaxed;
        telemetry.truePeak.store (truePeak, relaxed);
        telemetry.momentary.store (outMeter.getMomentary(), relaxed);
        telemetry.shortTerm.store (outMeter.getShortTerm(), relaxed);
        telemetry.integrated.store (outMeter.getIntegrated(), relaxed);
        telemetry.range.store (outMeter.getRange(), relaxed);
        telemetry.glueGr.store (glue.reductionDb(), relaxed);
        telemetry.limiterGr.store (limiter.reductionDb(), relaxed);
        for (int b = 0; b < 3; ++b)
            telemetry.bandGr[(size_t) b].store (multiband.reductionDb (b), relaxed);
        const float energy = std::sqrt (corrLL * corrRR);
        telemetry.correlation.store (energy > 1.0e-9f ? std::clamp (corrLR / energy, -1.0f, 1.0f) : 1.0f, relaxed);
        telemetry.matchDb.store (match.get(), relaxed);
        telemetry.learnSeconds.store (learnMeter.getSeconds(), relaxed);
        telemetry.learnLufs.store (learnMeter.getIntegrated(), relaxed);
    }

    double sampleRate = 44100.0;
    int latency = 0, slicePos = 0;

    Smooth input;
    Equalizer eq;
    GlueCompressor glue;
    Multiband multiband;
    Saturator saturator;
    Limiter limiter;

    StereoDelay dry;
    Fade bypass;
    Smooth match, matchFast;
    bool gainMatch = false;
    int ditherBits = 0;
    uint32_t seed = 0x2072beef;

    LoudnessMeter dryMeter, wetMeter, outMeter, learnMeter;
    std::array<TruePeakDetector, 2> peakUp;
    float truePeak = 0, corrLR = 0, corrLL = 0, corrRR = 0, correlationCoef = 1;
    std::atomic<bool> resetMetersFlag { false }, learnRestartFlag { false };
};
} // namespace kwad::dsp
