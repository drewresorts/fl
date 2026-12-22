// Tests for the audio engine. No JUCE, no host:
//   c++ -std=c++17 -O2 -I Source Tests/DspTests.cpp && ./a.out

#include "dsp/Engine.h"

#include <chrono>
#include <complex>
#include <cstdio>
#include <functional>
#include <memory>
#include <random>
#include <string>

using namespace kwad::dsp;

namespace
{
int failures = 0;

void check (bool ok, const char* what, double got, const char* want)
{
    std::printf ("  %s  %-58s %10.4f   (%s)\n", ok ? "ok  " : "FAIL", what, got, want);
    failures += ok ? 0 : 1;
}

struct Audio
{
    std::vector<float> l, r;
    explicit Audio (size_t n = 0) : l (n), r (n) {}
    size_t size() const { return l.size(); }
};

using Gen = std::function<std::pair<double, double> (size_t)>;

Audio make (double seconds, double sr, const Gen& g)
{
    Audio a ((size_t) (seconds * sr));
    for (size_t i = 0; i < a.size(); ++i)
    {
        const auto v = g (i);
        a.l[i] = (float) v.first;
        a.r[i] = (float) v.second;
    }
    return a;
}

Audio sine (double seconds, double sr, double hz, double db, double phase = 0)
{
    const double amp = std::pow (10.0, db / 20.0);
    return make (seconds, sr, [=] (size_t i)
    {
        const double v = amp * std::sin (2 * kPi * hz * (double) i / sr + phase);
        return std::make_pair (v, v);
    });
}

/** Something like a mix: kick, bass, bright noise hats and a wide pad. */
Audio song (double seconds, double sr, double gainDb = 0, unsigned seed = 1)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> white (-1, 1);
    const double g = std::pow (10.0, gainDb / 20.0);
    return make (seconds, sr, [&] (size_t i)
    {
        const double t = (double) i / sr, beat = std::fmod (t, 0.5), hat = std::fmod (t, 0.125);
        const double kick = 0.6 * std::exp (-beat * 9) * std::sin (2 * kPi * (48 * beat + 9 * (1 - std::exp (-beat * 35))));
        const double bass = 0.2 * std::sin (2 * kPi * 55 * t) * (beat > 0.12 ? 1 : 0.3);
        const double hats = 0.15 * white (rng) * std::exp (-hat * 60);
        const double padL = 0.05 * (std::sin (2 * kPi * 440 * t) + std::sin (2 * kPi * 659 * t));
        const double padR = 0.05 * (std::sin (2 * kPi * 442 * t) + std::sin (2 * kPi * 655 * t));
        return std::make_pair (g * (kick + bass + hats + padL), g * (kick + bass - 0.3 * hats + padR));
    });
}

Audio run (Engine& e, Audio a, int block = 512)
{
    for (size_t i = 0; i < a.size(); i += (size_t) block)
        e.process (a.l.data() + i, a.r.data() + i, (int) std::min ((size_t) block, a.size() - i));
    return a;
}

Audio render (double sr, const EngineParams& p, Audio a)
{
    auto e = std::make_unique<Engine>();
    e->prepare (sr, p);
    return run (*e, std::move (a));
}

double samplePeakDb (const Audio& a, size_t from = 0)
{
    double m = 1e-9;
    for (size_t i = from; i < a.size(); ++i)
        m = std::max ({ m, (double) std::abs (a.l[i]), (double) std::abs (a.r[i]) });
    return 20 * std::log10 (m);
}

/** Reference true peak: 16x, 192-tap Blackman-windowed sinc, unrelated to the plugin's own filter. */
double truePeakDb (const Audio& a)
{
    static constexpr int half = 96, factor = 16;
    static const auto table = []
    {
        std::vector<std::array<double, 2 * half>> t (factor);
        for (int p = 0; p < factor; ++p)
            for (int k = 0; k < 2 * half; ++k)
            {
                const double x = (k - half + 1) - p / (double) factor;
                const double w = 0.42 + 0.5 * std::cos (kPi * x / half) + 0.08 * std::cos (2 * kPi * x / half);
                t[(size_t) p][(size_t) k] = (std::abs (x) < 1e-12 ? 1.0 : std::sin (kPi * x) / (kPi * x)) * w;
            }
        return t;
    }();

    double peak = 1e-9;
    for (const auto* ch : { &a.l, &a.r })
        for (size_t i = half; i + half < ch->size(); ++i)
        {
            // Only bother where a peak is plausible.
            if (std::abs ((*ch)[i]) < 0.3f && std::abs ((*ch)[i + 1]) < 0.3f) continue;
            for (const auto& row : table)
            {
                double s = 0;
                for (int k = 0; k < 2 * half; ++k)
                    s += row[(size_t) k] * (*ch)[i + (size_t) k + 1 - half];
                peak = std::max (peak, std::abs (s));
            }
        }
    return 20 * std::log10 (peak);
}

/** Steep linear-phase low-pass for making test signals. */
Audio lowPass (const Audio& a, double hz, double sr)
{
    constexpr int half = 200;
    std::vector<double> h (2 * half + 1);
    for (int i = -half; i <= half; ++i)
    {
        const double x = 2 * hz / sr * i;
        h[(size_t) (i + half)] = 2 * hz / sr * (i ? std::sin (kPi * x) / (kPi * x) : 1.0)
                               * (0.42 + 0.5 * std::cos (kPi * i / half) + 0.08 * std::cos (2 * kPi * i / half));
    }
    Audio out (a.size());
    for (size_t n = half; n + half < a.size(); ++n)
        for (int i = -half; i <= half; ++i)
        {
            out.l[n] += (float) (h[(size_t) (i + half)] * a.l[n - (size_t) (i + half) + half]);
            out.r[n] += (float) (h[(size_t) (i + half)] * a.r[n - (size_t) (i + half) + half]);
        }
    return out;
}

/** Windowed single-bin DFT, amplitude in dB (a full-scale sine reads 0). */
double toneDb (const std::vector<float>& x, size_t from, size_t n, double hz, double sr)
{
    std::complex<double> s = 0;
    double w = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double p = 2 * kPi * (double) i / (double) n;
        const double win = 0.35875 - 0.48829 * std::cos (p) + 0.14128 * std::cos (2 * p) - 0.01168 * std::cos (3 * p);
        s += win * x[from + i] * std::polar (1.0, -2 * kPi * hz * (double) i / sr);
        w += win;
    }
    return 20 * std::log10 (std::max (1e-12, 2 * std::abs (s) / w));
}

double impulseMagDb (const std::vector<float>& h, double hz, double sr)
{
    std::complex<double> s = 0;
    for (size_t i = 0; i < h.size(); ++i)
        s += (double) h[i] * std::polar (1.0, -2 * kPi * hz * (double) i / sr);
    return 20 * std::log10 (std::abs (s));
}

Audio impulse (size_t n, float amp = 0.25f)
{
    Audio a (n);
    a.l[0] = a.r[0] = amp;
    return a;
}

EngineParams everythingOn()
{
    EngineParams p;
    p.eq.lowCutHz = 28; p.eq.lowDb = 1.5f; p.eq.lowMidDb = -2; p.eq.highMidDb = 1; p.eq.highDb = 2;
    p.glue.on = true;
    p.multiband.dynamicsOn = p.multiband.imageOn = true;
    p.multiband.bands[0].width = 0; p.multiband.bands[2].width = 1.3f;
    p.saturator.on = true;
    p.limiter.gainDb = 6;
    return p;
}

//==============================================================================
void testEqMatchesAnalogue()
{
    std::printf ("EQ follows the analogue curve up to 20 kHz at 44.1 kHz\n");
    const double sr = 44100;
    double worst = 0, worstShelf = 0;
    for (double f0 : { 100.0, 1000.0, 5000.0, 10000.0, 14000.0 })
        for (double g : { -12.0, -4.0, 3.0, 9.0 })
        {
            const double A = std::pow (10.0, g / 40), Q = 0.9, S = 0.7071;
            const auto b = matched::bell (sr, f0, Q, g), h = matched::highShelf (sr, f0, S, g), l = matched::lowShelf (sr, f0, S, g);
            for (double f = 20; f < 20000; f *= 1.03)
            {
                const std::complex<double> s (0, f / f0);
                const auto db = [] (std::complex<double> v) { return 20 * std::log10 (std::abs (v)); };
                const auto err = [&] (const BiquadCoeffs& c, std::complex<double> ref)
                { return std::abs (10 * std::log10 (c.magnitudeSquared (2 * kPi * f / sr)) - db (ref)); };
                worst = std::max (worst, err (b, (s * s + s * (A / Q) + 1.0) / (s * s + s / (A * Q) + 1.0)));
                const double rA = std::sqrt (A);
                worstShelf = std::max (worstShelf, err (h, A * (A * s * s + rA / S * s + 1.0) / (s * s + rA / S * s + A)));
                worstShelf = std::max (worstShelf, err (l, A * (s * s + rA / S * s + A) / (A * s * s + rA / S * s + 1.0)));
            }
        }
    check (worst < 1.0, "bell: worst error, dB", worst, "< 1");
    check (worstShelf < 0.8, "shelves: worst error, dB", worstShelf, "< 0.8");

    // And the audio path agrees with the curve the editor draws.
    EngineParams p;
    p.limiter.on = false;
    p.eq.highMidDb = 6; p.eq.highDb = -3; p.eq.lowDb = 2; p.eq.lowCutHz = 40;
    const auto out = render (sr, p, impulse (32768));
    const auto bands = designEqBands (sr, p.eq);
    double diff = 0;
    for (double f = 25; f < 20000; f *= 1.2)
    {
        double want = lowCutResponseDb ((float) f, 40) + 20 * std::log10 (0.25);
        for (auto& b : bands) want += 10 * std::log10 (b.magnitudeSquared (2 * kPi * f / sr));
        diff = std::max (diff, std::abs (want - impulseMagDb (out.l, f, sr)));
    }
    check (diff < 0.05, "audio vs drawn curve: worst error, dB", diff, "< 0.05");
}

void testTransparency()
{
    std::printf ("Default settings leave audio alone; reported latency is right\n");
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        auto e = std::make_unique<Engine>();
        e->prepare (sr, {});
        const auto in = song (2, sr, -4);
        const auto out = run (*e, in);
        const size_t lat = (size_t) e->getLatency();
        double worst = 1e-12;
        for (size_t i = lat; i < in.size(); ++i)
            worst = std::max (worst, (double) std::abs (out.l[i] - in.l[i - lat]));
        check (20 * std::log10 (worst) < -110, "residual after subtracting the input, dB", 20 * std::log10 (worst), "< -110");
    }

    // Bypassed audio must be bit-identical, whatever the modules are doing.
    auto p = everythingOn();
    p.bypass = true;
    auto e = std::make_unique<Engine>();
    e->prepare (48000, p);
    const auto in = song (1, 48000);
    const auto out = run (*e, in);
    int wrong = 0;
    for (size_t i = (size_t) e->getLatency(); i < in.size(); ++i)
        wrong += out.l[i] != in.l[i - (size_t) e->getLatency()];
    check (wrong == 0, "bypass: samples that differ", wrong, "0");

    // Linear-phase stages keep an impulse exactly at the reported latency.
    EngineParams sat;
    sat.saturator.on = true; sat.saturator.driveDb = 0;
    e->prepare (48000, sat);
    const auto h = run (*e, impulse (4096, 0.01f));
    const auto at = std::max_element (h.l.begin(), h.l.end()) - h.l.begin();
    check (at == e->getLatency(), "impulse position minus latency", (double) (at - e->getLatency()), "0");
}

void testCrossoverIsFlat()
{
    std::printf ("Multiband crossover sums flat\n");
    EngineParams p;
    p.limiter.on = false;
    p.multiband.imageOn = true;     // widths at 100 %, so splitting should be inaudible
    const double sr = 48000;
    const auto h = render (sr, p, impulse (32768));
    double worst = 0;
    for (double f = 20; f < 21000; f *= 1.05)
        worst = std::max (worst, std::abs (impulseMagDb (h.l, f, sr) - 20 * std::log10 (0.25)));
    check (worst < 0.02, "worst deviation, dB", worst, "< 0.02");

    p.multiband.bands[0].width = 0;
    auto side = make (1, sr, [=] (size_t i) { const double v = 0.3 * std::sin (2 * kPi * 40 * (double) i / sr); return std::make_pair (v, -v); });
    const auto out = render (sr, p, side);
    check (samplePeakDb (out, 24000) < -35, "40 Hz side signal with low width at 0 %, dB", samplePeakDb (out, 24000), "< -35");
}

void testCompressors()
{
    std::printf ("Compressors reach the textbook gain reduction\n");
    EngineParams p;
    p.limiter.on = false;
    p.glue.on = true;
    p.glue.comp = { -20, 4, 10, 100, false };
    p.glue.sidechainHz = 20;
    const double sr = 48000;
    auto out = render (sr, p, sine (2, sr, 1000, -8));
    check (std::abs (samplePeakDb (out, 72000) - -17.0) < 0.15, "glue: -8 dB in, -20 threshold, 4:1", samplePeakDb (out, 72000), "-17.0");

    p.glue.mix = 0.5f;
    out = render (sr, p, sine (2, sr, 1000, -8));
    const double want = 20 * std::log10 (0.5 * (std::pow (10, -8 / 20.0) + std::pow (10, -17 / 20.0)));
    check (std::abs (samplePeakDb (out, 72000) - want) < 0.15, "glue: same at 50 % mix", samplePeakDb (out, 72000), "-11.4");

    p.glue.on = false;
    p.multiband.dynamicsOn = true;
    p.multiband.bands[1].comp = { -20, 2, 10, 100, false };
    for (int b : { 0, 2 }) p.multiband.bands[(size_t) b].comp.thresholdDb = 0;
    out = render (sr, p, sine (2, sr, 700, -8));
    check (std::abs (samplePeakDb (out, 72000) - -14.0) < 0.2, "mid band: -8 dB in, -20 threshold, 2:1", samplePeakDb (out, 72000), "-14.0");
}

void testLimiterCeiling()
{
    std::printf ("Limiter never passes the ceiling\n");
    std::mt19937 rng (7);
    std::uniform_real_distribution<double> white (-1, 1);

    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        std::vector<std::pair<const char*, Audio>> cases;
        cases.push_back ({ "song +12 dB", song (3, sr, 12) });
        // Unfiltered noise is the worst case: it has full energy right up to Nyquist,
        // where no practical detector is exact. Music has next to nothing there.
        cases.push_back ({ "white noise +6 dB", make (1, sr, [&] (size_t) { return std::make_pair (2 * white (rng), 2 * white (rng)); }) });
        cases.push_back ({ "fs/4 sine at 45 degrees", sine (0.5, sr, sr / 4, 6, kPi / 4) });
        cases.push_back ({ "square bursts", make (1, sr, [=] (size_t i) { const double v = (i / 2000) % 2 ? ((i / 37) % 2 ? 1.5 : -1.5) : 0.01; return std::make_pair (v, v); }) });

        for (auto& c : cases)
            for (bool autoRelease : { true, false })
            {
                EngineParams p;
                p.limiter = { true, 6, -1, 10, autoRelease, true };
                const auto out = render (sr, p, c.second);
                const std::string label = std::string (c.first) + (autoRelease ? ", auto" : ", 10 ms") + " @ " + std::to_string ((int) sr);
                check (samplePeakDb (out) <= -0.9999, (label + ": sample peak").c_str(), samplePeakDb (out), "<= -1");
                const double tp = truePeakDb (out);
                check (tp <= -0.7, (label + ": true peak").c_str(), tp, "<= -0.7: content up to Nyquist");
            }
    }

    {
        const double sr = 44100;
        const auto noise = lowPass (make (1, sr, [&] (size_t) { return std::make_pair (2 * white (rng), 2 * white (rng)); }), 20000, sr);
        EngineParams p;
        p.limiter = { true, 6, -1, 10, true, true };
        const double tp = truePeakDb (render (sr, p, noise));
        check (tp <= -1.0, "noise up to 20 kHz @ 44100: true peak", tp, "<= -1.0");
        const double tp2 = truePeakDb (render (sr, p, lowPass (song (3, sr, 12), 20000, sr)));
        check (tp2 <= -1.0, "song up to 20 kHz @ 44100: true peak", tp2, "<= -1.0");
    }

    // The gain alone must do the work: peaks above the ceiling after limiting would mean the safety clip is active.
    auto l = std::make_unique<Limiter>();
    LimiterParams lp { true, 12, 0, 50, false, false };
    l->setParams (lp);
    l->prepare (48000);
    l->setParams (lp);
    l->reset();
    auto in = song (3, 48000, 6);
    auto out = in;
    for (size_t i = 0; i + 32 <= out.size(); i += 32) l->process (out.l.data() + i, out.r.data() + i, 32);
    int flat = 0;
    for (size_t i = 1; i < out.size(); ++i) flat += std::abs (out.l[i]) >= 1.0f && std::abs (out.l[i - 1]) >= 1.0f;
    check (flat == 0, "consecutive samples stuck at the ceiling", flat, "0: no clipping");
}

void testSaturatorAliasing()
{
    std::printf ("Saturator: harmonics without audible aliasing\n");
    const double sr = 44100;
    const char* names[] = { "tape", "tube", "clip" };
    for (int mode = 0; mode < 3; ++mode)
    {
        EngineParams p;
        p.limiter.on = false;
        p.saturator = { true, mode, 9, 1, 0 };
        const auto out = render (sr, p, sine (2, sr, 7001, -6));
        const double fund = toneDb (out.l, 40000, 32768, 7001, sr);
        double worst = -200;
        for (int k = 4; k <= 12; ++k)          // these all land above Nyquist and would fold back
        {
            double f = std::fmod (7001.0 * k, sr);
            if (f > sr / 2) f = sr - f;
            if (f < 19500 && std::abs (f - 7001) > 50 && std::abs (f - 14002) > 50)
                worst = std::max (worst, toneDb (out.l, 40000, 32768, f, sr) - fund);
        }
        check (worst < -60, (std::string (names[mode]) + ": strongest alias, dB below the tone").c_str(), worst, "< -60");

        const auto low = render (sr, p, sine (2, sr, 1000, -6));
        const int k = mode == SaturatorParams::tube ? 2 : 3;
        const double harmonic = toneDb (low.l, 40000, 32768, 1000.0 * k, sr) - toneDb (low.l, 40000, 32768, 1000, sr);
        check (harmonic > -35 && harmonic < -8, (std::string (names[mode]) + ": main harmonic, dB below the tone").c_str(), harmonic, "-35 to -8");

        const auto quiet = render (sr, p, sine (1, sr, 1000, -50));
        check (std::abs (samplePeakDb (quiet, 30000) - -50) < 0.1, (std::string (names[mode]) + ": quiet level is unchanged, dB").c_str(), samplePeakDb (quiet, 30000), "-50");

        // DC offset over whole cycles
        double dc = 0;
        const auto tone = render (sr, p, sine (3, sr, 441, -6));
        for (size_t i = 100000; i < 130000; ++i) dc += tone.l[i];
        check (std::abs (dc / 30000) < 2e-4, (std::string (names[mode]) + ": DC offset").c_str(), dc / 30000, "0");
    }
}

float integrated (const Audio& a, double sr, float* lra = nullptr)
{
    auto m = std::make_unique<LoudnessMeter>();
    m->prepare (sr);
    m->process (a.l.data(), a.r.data(), (int) a.size());
    if (lra) *lra = m->getRange();
    return m->getIntegrated();
}

Audio steps (double sr, std::initializer_list<std::pair<double, double>> parts)
{
    Audio a;
    for (auto& s : parts)
    {
        const auto b = sine (s.first, sr, 1000, s.second);
        a.l.insert (a.l.end(), b.l.begin(), b.l.end());
        a.r.insert (a.r.end(), b.r.begin(), b.r.end());
    }
    return a;
}

void testLoudness()
{
    std::printf ("Loudness meter passes EBU Tech 3341 / 3342 cases\n");
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        const float a = integrated (sine (20, sr, 1000, -23), sr);
        check (std::abs (a + 23) <= 0.1, "3341 case 1: -23 dBFS stereo sine", a, "-23.0 +/- 0.1");
    }
    const double sr = 48000;
    float v = integrated (steps (sr, { { 10, -36 }, { 60, -23 }, { 10, -36 } }), sr);
    check (std::abs (v + 23) <= 0.1, "3341 case 3: relative gate", v, "-23.0 +/- 0.1");
    v = integrated (steps (sr, { { 10, -72 }, { 10, -36 }, { 60, -23 }, { 10, -36 }, { 10, -72 } }), sr);
    check (std::abs (v + 23) <= 0.1, "3341 case 4: absolute gate", v, "-23.0 +/- 0.1");
    v = integrated (steps (sr, { { 20, -26 }, { 20.1, -20 }, { 20, -26 } }), sr);
    check (std::abs (v + 23) <= 0.1, "3341 case 5", v, "-23.0 +/- 0.1");

    float lra = 0;
    integrated (steps (sr, { { 20, -20 }, { 20, -30 } }), sr, &lra);
    check (std::abs (lra - 10) <= 1, "3342 case 1: range", lra, "10 +/- 1");
    integrated (steps (sr, { { 20, -20 }, { 20, -15 } }), sr, &lra);
    check (std::abs (lra - 5) <= 1, "3342 case 2: range", lra, "5 +/- 1");

    auto e = std::make_unique<Engine>();
    EngineParams p; p.bypass = true;
    e->prepare (sr, p);
    // Steady part only: the burst's own switch-on overshoots, as it should.
    auto tone = sine (1, sr, sr / 4, 20 * std::log10 (0.5), kPi / 4);
    for (size_t i = 0; i < 2000; ++i) { const float f = 0.5f - 0.5f * (float) std::cos (kPi * (double) i / 2000); tone.l[i] *= f; tone.r[i] *= f; }
    run (*e, tone);
    const double tp = 20 * std::log10 (e->telemetry.truePeak.load());
    check (tp > -6.4 && tp < -5.8, "3341 case 16: true peak of fs/4 sine", tp, "-6.0 +0.2 / -0.4");
}

void testBlockSizeDoesNotMatter()
{
    std::printf ("FL Studio's changing buffer sizes do not change the sound\n");
    const auto in = song (2, 44100);
    const auto p = everythingOn();
    const auto ref = render (44100, p, in);
    auto e = std::make_unique<Engine>();
    e->prepare (44100, p);
    auto a = in;
    std::mt19937 rng (3);
    for (size_t i = 0; i < a.size();)
    {
        const int n = (int) std::min (a.size() - i, (size_t) (1 + rng() % 1500));
        e->process (a.l.data() + i, a.r.data() + i, n);
        i += (size_t) n;
    }
    int diff = 0;
    for (size_t i = 0; i < a.size(); ++i) diff += a.l[i] != ref.l[i] || a.r[i] != ref.r[i];
    check (diff == 0, "samples that differ, random blocks vs 512", diff, "0");
}

void testRobustness()
{
    std::printf ("Survives bad input and wild automation\n");
    auto e = std::make_unique<Engine>();
    e->prepare (44100, everythingOn());
    auto a = song (1, 44100);
    a.l[1000] = NAN; a.r[1500] = INFINITY; a.l[2000] = -1e30f;
    const auto out = run (*e, a);
    bool finite = true;
    for (size_t i = 0; i < out.size(); ++i) finite &= std::isfinite (out.l[i]) && std::isfinite (out.r[i]);
    check (finite && samplePeakDb (out, 30000) > -20, "still playing after NaN and infinity, peak dB", samplePeakDb (out, 30000), "> -20");

    std::mt19937 rng (11);
    const auto u = [&] (double lo, double hi) { return (float) std::uniform_real_distribution<double> (lo, hi) (rng); };
    double worst = -200;
    finite = true;
    e->prepare (44100, {});
    for (int k = 0; k < 1500; ++k)
    {
        EngineParams p;
        p.inputDb = u (-12, 12);
        p.eq = { rng() % 2 == 0, u (10, 200), u (30, 400), u (-12, 12), u (80, 2000), u (-12, 12), u (0.2, 8),
                 u (600, 12000), u (-12, 12), u (0.2, 8), u (3000, 18000), u (-12, 12) };
        p.glue.on = rng() % 2; p.glue.comp = { u (-40, 0), u (1, 10), u (0.1, 100), u (20, 1000), rng() % 2 == 0 };
        p.multiband.dynamicsOn = rng() % 2; p.multiband.imageOn = rng() % 2;
        p.multiband.lowCrossHz = u (40, 500); p.multiband.highCrossHz = u (1000, 12000);
        for (auto& b : p.multiband.bands) b = { { u (-50, 0), u (1, 10), u (0.1, 100), u (20, 1000), false }, u (-12, 12), u (0, 2) };
        p.saturator = { rng() % 2 == 0, (int) (rng() % 3), u (0, 18), u (0, 1), u (-6, 6) };
        p.limiter = { true, u (0, 24), -0.3f, u (10, 1000), rng() % 2 == 0, rng() % 2 == 0 };
        e->setParams (p);
        auto b = song (0.02, 44100, 0, (unsigned) k);
        b = run (*e, b);
        for (size_t i = 0; i < b.size(); ++i) finite &= std::isfinite (b.l[i]) && std::isfinite (b.r[i]);
        worst = std::max (worst, samplePeakDb (b));
    }
    check (finite, "fuzz: every sample finite", finite, "1");
    check (worst <= -0.2999, "fuzz: highest peak, dB", worst, "<= -0.3");
}

void testSwitchingIsClickFree()
{
    std::printf ("Switching modules does not click\n");
    auto e = std::make_unique<Engine>();
    EngineParams p;
    p.limiter.ceilingDb = 0;
    e->prepare (48000, p);
    const auto in = sine (4, 48000, 100, -12);
    auto a = in;
    std::mt19937 rng (5);
    for (size_t i = 0; i + 2400 <= a.size(); i += 2400)
    {
        p.eq.on = rng() % 2; p.eq.highDb = 6; p.eq.lowCutHz = rng() % 2 ? 10.f : 30.f;
        p.glue.on = rng() % 2; p.multiband.dynamicsOn = rng() % 2; p.multiband.imageOn = rng() % 2;
        p.saturator.on = rng() % 2; p.saturator.mode = (int) (rng() % 3); p.bypass = rng() % 4 == 0; p.gainMatch = rng() % 2;
        e->setParams (p);
        e->process (a.l.data() + i, a.r.data() + i, 2400);
    }
    double jump = 0;   // energy far above 100 Hz shows up as a large third difference
    for (size_t i = 2400; i < a.size(); ++i)      // skips the test tone's own hard start
        jump = std::max (jump, std::abs ((double) a.l[i] - 3.0 * a.l[i - 1] + 3.0 * a.l[i - 2] - a.l[i - 3]));
    check (20 * std::log10 (jump) < -60, "largest discontinuity, dBFS", 20 * std::log10 (jump), "< -60");
}

void testMonitorAndDither()
{
    std::printf ("Gain match and dither\n");
    EngineParams p;
    p.limiter.gainDb = 8;
    const double sr = 48000;
    const auto in = song (14, sr, -14);
    const float before = integrated (in, sr);
    const float loud = integrated (render (sr, p, in), sr);
    p.gainMatch = true;
    auto out = render (sr, p, in);
    Audio tail (0);
    tail.l.assign (out.l.end() - 4 * 48000, out.l.end());
    tail.r.assign (out.r.end() - 4 * 48000, out.r.end());
    const float matched = integrated (tail, sr);
    check (loud - before > 5, "master is louder by, LU", loud - before, "> 5");
    check (std::abs (matched - before) < 0.4, "difference with gain match on, LU", matched - before, "0 +/- 0.4");

    EngineParams d;
    d.ditherBits = 16;
    out = render (sr, d, sine (1, sr, 1000, -60));
    double off = 0;
    for (float v : out.l) off = std::max (off, std::abs (v * 32768.0 - std::round (v * 32768.0)));
    check (off < 1e-6, "16-bit output sits on the 16-bit grid", off, "0");
    const double h3 = toneDb (out.l, 8000, 32768, 3000, sr);
    check (h3 < -110, "3rd harmonic of a -60 dB tone, dBFS", h3, "< -110");
}

void testSpeed()
{
    const auto in = song (10, 44100);
    const auto t0 = std::chrono::steady_clock::now();
    render (44100, everythingOn(), in);
    const double s = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    std::printf ("CPU with every module on\n");
    check (s < 10 * 0.5, "percent of one core at 44.1 kHz", s * 10, "< 50");
}
} // namespace

int main()
{
    testEqMatchesAnalogue();
    testTransparency();
    testCrossoverIsFlat();
    testCompressors();
    testLimiterCeiling();
    testSaturatorAliasing();
    testLoudness();
    testBlockSizeDoesNotMatter();
    testRobustness();
    testSwitchingIsClickFree();
    testMonitorAndDither();
    testSpeed();
    std::printf ("\n%s (%d failed)\n", failures ? "FAILED" : "All DSP tests passed", failures);
    return failures ? 1 : 0;
}
