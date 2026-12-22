#pragma once
#include "Oversampler.h"

namespace kwad::dsp
{
struct SaturatorParams
{
    enum Mode { tape, tube, clip };
    bool on = false;
    int mode = tape;
    float driveDb = 4.0f, mix = 1.0f, trimDb = 0.0f;
};

/** Waveshaper at 4x sample rate. Quiet material passes at its original level
    whatever the drive, so turning it up adds density rather than volume. */
class Saturator
{
public:
    static constexpr int latency = Upsampler::latency + Downsampler::latency;

    void prepare (double sr)
    {
        dcCoef = onePoleCoef (1.0 / (2.0 * kPi * 4.0), sr);
        fade.prepare (0.02, sr);
        modeFade.prepare (0.02, sr);
        for (auto* s : { &drive, &mix, &trim }) s->prepare (0.02, sr);
        dry.prepare (latency);
        reset();
    }

    void reset()
    {
        for (auto& u : up)   u.reset();
        for (auto& d : down) d.reset();
        dry.reset();
        dc = {};
        fade.snap();
        modeFade.set (true); modeFade.snap();
        for (auto* s : { &drive, &mix, &trim }) s->snap();
        mode = previousMode = wantedMode;
        warmUp = 0;
        wasActive = ! fade.idle();
    }

    void setParams (const SaturatorParams& p)
    {
        fade.set (p.on);
        drive.setTarget (p.driveDb);
        mix.setTarget (p.mix);
        trim.setTarget (p.trimDb);
        wantedMode = p.mode;
    }

    /** The transfer curve, at unity small-signal gain. g is the linear drive. */
    static float shape (int mode, float x, float g)
    {
        const float d = x * g;
        switch (mode)
        {
            case SaturatorParams::tube:
            {
                constexpr float bias = 0.35f, offset = 0.33637554f /* tanh (bias) */;
                return (std::tanh (d + bias) - offset) / (g * (1.0f - offset * offset));
            }
            case SaturatorParams::clip:
            {
                // Dead straight up to 70 % of full scale, then a short round-off.
                constexpr float knee = 0.7f;
                const float a = std::abs (d);
                if (a <= knee) return x;
                return std::copysign (knee + (1.0f - knee) * std::tanh ((a - knee) / (1.0f - knee)), d) / g;
            }
            default:
                return std::tanh (d) / g;
        }
    }

    void process (float* l, float* r, int n)
    {
        if (wantedMode != mode && modeFade.get() == 1.0f)   // otherwise wait for the running crossfade
        {
            previousMode = mode;
            mode = wantedMode;
            modeFade.set (false); modeFade.snap();
            modeFade.set (true);
        }

        const bool active = ! fade.idle();
        if (! active && wasActive)
        {
            for (auto& u : up)   u.reset();
            for (auto& d : down) d.reset();
            dc = {};
        }
        if (active && ! wasActive)
            warmUp = latency;
        wasActive = active;

        for (int i = 0; i < n; ++i)
        {
            float wetL = l[i], wetR = r[i];
            dry.process (l[i], r[i]);

            if (! active)
            {
                fade.next();
                continue;
            }

            const float g = dbToGain (drive.next()), blend = modeFade.next();
            const float out = dbToGain (trim.next());
            wetL = channel (0, wetL, g, blend) * out;
            wetR = channel (1, wetR, g, blend) * out;

            // The oversampling filters start out empty; stay dry until they have filled.
            const float amount = warmUp > 0 ? 0.0f : fade.next();
            warmUp = std::max (0, warmUp - 1);

            const float f = amount * mix.next();
            l[i] += f * (wetL - l[i]);
            r[i] += f * (wetR - r[i]);
        }
    }

private:
    float channel (size_t ch, float x, float g, float blend)
    {
        auto v = up[ch].process (x);
        for (auto& s : v)
        {
            const float now = shape (mode, s, g);
            s = blend >= 1.0f ? now : shape (previousMode, s, g) * (1.0f - blend) + now * blend;
        }
        const float y = down[ch].process (v);

        // The asymmetric tube curve creates an offset; remove it in step with the crossfade.
        const float tube = (mode == SaturatorParams::tube ? blend : 0.0f)
                         + (previousMode == SaturatorParams::tube ? 1.0f - blend : 0.0f);
        dc[ch] += dcCoef * (y - dc[ch]);
        return y - tube * dc[ch];
    }

    std::array<Upsampler, 2> up;
    std::array<Downsampler, 2> down;
    StereoDelay dry;
    std::array<float, 2> dc {};
    float dcCoef = 0;
    Fade fade, modeFade;
    Smooth drive, mix, trim;
    int mode = 0, previousMode = 0, wantedMode = 0;
    int warmUp = 0;
    bool wasActive = false;
};
} // namespace kwad::dsp
