#pragma once
// Shared helpers for the audio engine. Everything in Source/dsp is plain C++17
// with no JUCE dependency, so it can be unit-tested without a plugin host.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace kwad::dsp
{
constexpr double kPi = 3.14159265358979323846;

/** The engine runs in slices of at most this many samples. Control-rate values
    (filter coefficients) update once per slice, on a counter that ignores the
    host's block boundaries, so the sound never depends on the buffer size. */
constexpr int kSlice = 32;

inline float dbToGain (float db)   { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g)    { return 20.0f * std::log10 (std::max (g, 1.0e-7f)); }
inline float powerToDb (float p)   { return 10.0f * std::log10 (std::max (p, 1.0e-14f)); }

/** Per-step coefficient of a one-pole smoother with the given time constant. */
inline float onePoleCoef (double seconds, double rate)
{
    return seconds <= 0.0 ? 1.0f : (float) (1.0 - std::exp (-1.0 / (seconds * rate)));
}

/** One-pole parameter smoother that lands exactly on its target. */
class Smooth
{
public:
    void prepare (double seconds, double rate) { coef = onePoleCoef (seconds, rate); }
    void setTarget (float t)                   { target = t; }
    void snap (float v)                        { target = value = v; }
    void snap()                                { value = target; }

    float next()
    {
        const float d = target - value;
        value = std::abs (d) < 1.0e-5f * (1.0f + std::abs (target)) ? target : value + coef * d;
        return value;
    }

    float get() const     { return value; }
    bool settled() const  { return value == target; }

private:
    float value = 0.0f, target = 0.0f, coef = 1.0f;
};

/** Linear 0..1 crossfade used to switch modules in and out without clicks. */
class Fade
{
public:
    void prepare (double seconds, double rate) { step = (float) (1.0 / (seconds * rate)); }
    void set (bool on)                         { target = on ? 1.0f : 0.0f; }
    void snap()                                { value = target; }

    float next()
    {
        if (value < target)      value = std::min (target, value + step);
        else if (value > target) value = std::max (target, value - step);
        return value;
    }

    bool idle() const   { return value == 0.0f && target == 0.0f; }
    float get() const   { return value; }

private:
    float value = 0.0f, target = 0.0f, step = 1.0f;
};

/** Fixed integer delay for a stereo pair. */
class StereoDelay
{
public:
    void prepare (int samples)
    {
        length = samples;
        buffer.assign ((size_t) std::max (1, samples) * 2, 0.0f);
        pos = 0;
    }

    void reset() { std::fill (buffer.begin(), buffer.end(), 0.0f); pos = 0; }

    void process (float& l, float& r)
    {
        if (length == 0)
            return;

        std::swap (l, buffer[(size_t) pos * 2]);
        std::swap (r, buffer[(size_t) pos * 2 + 1]);
        if (++pos == length)
            pos = 0;
    }

private:
    std::vector<float> buffer;
    int length = 0, pos = 0;
};
} // namespace kwad::dsp
