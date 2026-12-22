#pragma once
#include "../PluginProcessor.h"
#include "Look.h"

#include <juce_dsp/juce_dsp.h>

namespace kwad::ui
{
/** Spectrum before and after the chain, with the EQ curve and its handles on top. */
class Graph final : public Component,
                    public SettableTooltipClient
{
public:
    explicit Graph (MasterProcessor& p) : processor (p)
    {
        setTooltip ("Drag a point to set frequency and gain. Scroll on a mid point for width. Double-click to reset.");
        for (auto* s : { &pre, &post }) s->fill (minDb);
    }

    void setShowCrossovers (bool b) { showCrossovers = b; repaint(); }

    void update()
    {
        analyse (processor.before, pre);
        analyse (processor.after, post);
        repaint();
    }

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (colour::panel);
        g.fillRoundedRectangle (r, 8.0f);
        Graphics::ScopedSaveState save (g);
        Path clip;
        clip.addRoundedRectangle (r, 8.0f);
        g.reduceClipRegion (clip);

        drawGrid (g);

        const auto spectrum = spectrumPath (post);
        Path fill (spectrum);
        fill.lineTo (r.getRight(), r.getBottom());
        fill.lineTo (r.getX(), r.getBottom());
        fill.closeSubPath();
        g.setGradientFill ({ colour::ember.withAlpha (0.42f), 0, r.getY() + 30, colour::ember.withAlpha (0.03f), 0, r.getBottom(), false });
        g.fillPath (fill);
        g.setColour (colour::ember.withAlpha (0.75f));
        g.strokePath (spectrum, PathStrokeType (1.2f));
        g.setColour (colour::dim.withAlpha (0.45f));
        g.strokePath (spectrumPath (pre), PathStrokeType (1.0f));

        const auto p = processor.currentParams();
        if (showCrossovers)
            drawCrossovers (g, p.multiband);
        drawEq (g, p.eq);
    }

    void mouseMove (const MouseEvent& e) override
    {
        const int h = hitTestNode (e.position);
        if (h != hovered) { hovered = h; repaint(); }
        setMouseCursor (h >= 0 ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor);
    }

    void mouseExit (const MouseEvent&) override { hovered = -1; repaint(); }

    void mouseDown (const MouseEvent& e) override
    {
        dragged = hitTestNode (e.position);
        if (dragged < 0) return;
        forNode (dragged, [] (RangedAudioParameter& p) { p.beginChangeGesture(); });
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (dragged < 0) return;
        const auto& n = nodes[(size_t) dragged];
        set (n.freq, xToHz (e.position.x));
        if (n.gain != nullptr)
            set (n.gain, yToGain (e.position.y));
    }

    void mouseUp (const MouseEvent&) override
    {
        if (dragged >= 0)
            forNode (dragged, [] (RangedAudioParameter& p) { p.endChangeGesture(); });
        dragged = -1;
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        const int h = hitTestNode (e.position);
        if (h < 0) return;
        const auto& n = nodes[(size_t) h];
        auto* p = processor.state.getParameter (n.gain != nullptr ? n.gain : n.freq);
        processor.changeParameter (p->paramID.toRawUTF8(), p->convertFrom0to1 (p->getDefaultValue()));
    }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        const int h = hitTestNode (e.position);
        if (h < 0 || nodes[(size_t) h].q == nullptr) return;
        auto* p = processor.state.getParameter (nodes[(size_t) h].q);
        processor.changeParameter (nodes[(size_t) h].q, p->convertFrom0to1 (jlimit (0.0f, 1.0f, p->getValue() + w.deltaY * 0.3f)));
    }

private:
    static constexpr float minDb = -96.0f, topDb = 0.0f, gainRange = 15.0f, minHz = 20.0f, maxHz = 20000.0f;
    static constexpr int order = 12, fftSize = 1 << order, points = 380;
    using Curve = std::array<float, points>;

    struct Node { const char* name; const char* freq; const char* gain; const char* q; };
    static constexpr std::array<Node, 5> nodes {{
        { "Low cut",    id::eq_cut,  nullptr,     nullptr },
        { "Low shelf",  id::eq_ls_f, id::eq_ls_g, nullptr },
        { "Low mid",    id::eq_lm_f, id::eq_lm_g, id::eq_lm_q },
        { "High mid",   id::eq_hm_f, id::eq_hm_g, id::eq_hm_q },
        { "High shelf", id::eq_hs_f, id::eq_hs_g, nullptr } }};

    float hzToX (float hz) const   { return (float) getWidth() * std::log (hz / minHz) / std::log (maxHz / minHz); }
    float xToHz (float x) const    { return minHz * std::pow (maxHz / minHz, jlimit (0.0f, 1.0f, x / (float) getWidth())); }
    float gainToY (float db) const { return (float) getHeight() * (0.5f - db / (2.0f * gainRange)); }
    float yToGain (float y) const  { return (0.5f - y / (float) getHeight()) * 2.0f * gainRange; }

    float value (const char* pid) const { return processor.state.getRawParameterValue (pid)->load(); }

    void set (const char* pid, float v)
    {
        auto* p = processor.state.getParameter (pid);
        p->setValueNotifyingHost (p->convertTo0to1 (v));
    }

    template <typename Fn>
    void forNode (int index, Fn&& fn)
    {
        const auto& n = nodes[(size_t) index];
        for (auto* pid : { n.freq, n.gain })
            if (pid != nullptr) fn (*processor.state.getParameter (pid));
    }

    Point<float> position (size_t i) const
    {
        const float f = jlimit (minHz, maxHz, value (nodes[i].freq));
        return { jlimit (9.0f, (float) getWidth() - 9.0f, hzToX (f)), nodes[i].gain != nullptr ? gainToY (value (nodes[i].gain)) : gainToY (0) };
    }

    int hitTestNode (Point<float> pos) const
    {
        int best = -1;
        float distance = 16.0f;
        for (size_t i = 0; i < nodes.size(); ++i)
            if (const float d = position (i).getDistanceFrom (pos); d < distance)
            {
                distance = d;
                best = (int) i;
            }
        return best;
    }

    void analyse (const RecentAudio& source, Curve& curve)
    {
        source.copyLatest (fftData.data(), fftSize);
        std::fill (fftData.begin() + fftSize, fftData.end(), 0.0f);
        window.multiplyWithWindowingTable (fftData.data(), (size_t) fftSize);
        fft.performFrequencyOnlyForwardTransform (fftData.data(), true);

        const float binHz = (float) processor.getRate() / (float) fftSize;
        const float scale = 2.0f / (float) fftSize;
        for (int i = 0; i < points; ++i)
        {
            const float lo = pointHz ((float) i - 0.5f) / binHz, hi = pointHz ((float) i + 0.5f) / binHz;
            float m = 0;
            if (hi - lo < 1.5f)
            {
                const float b = jmin (0.5f * (lo + hi), (float) (fftSize / 2 - 1));
                const int k = (int) b;
                m = fftData[(size_t) k] + (b - (float) k) * (fftData[(size_t) k + 1] - fftData[(size_t) k]);
            }
            else
                for (int k = (int) lo; k <= jmin ((int) hi, fftSize / 2); ++k)
                    m = jmax (m, fftData[(size_t) k]);

            // Tilted 3 dB per octave around 1 kHz, so a balanced mix looks roughly level.
            const float db = Decibels::gainToDecibels (m * scale, -140.0f) + 3.0f * std::log2 (pointHz ((float) i) / 1000.0f);
            auto& c = curve[(size_t) i];
            c = db > c ? c + 0.6f * (db - c) : jmax (db, c - 1.6f);
            c = jmax (c, minDb - 10.0f);
        }
    }

    static float pointHz (float i) { return minHz * std::pow (maxHz / minHz, i / (float) (points - 1)); }

    Path spectrumPath (const Curve& c) const
    {
        Path p;
        for (int i = 0; i < points; ++i)
        {
            const float x = (float) getWidth() * (float) i / (float) (points - 1);
            const float y = jmap (c[(size_t) i], minDb, topDb, (float) getHeight() + 2.0f, 6.0f);
            i == 0 ? p.startNewSubPath (x, y) : p.lineTo (x, y);
        }
        return p;
    }

    void drawGrid (Graphics& g) const
    {
        g.setFont (font (11.0f));
        for (float f : { 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f })
        {
            const float x = hzToX (f);
            g.setColour (colour::line.withAlpha (0.6f));
            g.drawVerticalLine (roundToInt (x), 0, (float) getHeight() - 18);
            g.setColour (colour::faint);
            g.drawText (f < 1000 ? String ((int) f) : String ((int) f / 1000) + "k", roundToInt (x) - 20, getHeight() - 17, 40, 14, Justification::centred, false);
        }
        for (int db : { -12, -6, 0, 6, 12 })
        {
            const float y = gainToY ((float) db);
            g.setColour (colour::line.withAlpha (db == 0 ? 1.0f : 0.6f));
            g.drawHorizontalLine (roundToInt (y), 0, (float) getWidth() - 30);
            g.setColour (colour::faint);
            g.drawText ((db > 0 ? "+" : "") + String (db), getWidth() - 30, roundToInt (y) - 7, 24, 14, Justification::centredRight, false);
        }
    }

    void drawCrossovers (Graphics& g, const dsp::MultibandParams& p) const
    {
        g.setColour (colour::glow.withAlpha (0.7f));
        const float dashes[] = { 4.0f, 4.0f };
        for (float f : { p.lowCrossHz, p.highCrossHz })
            g.drawDashedLine ({ hzToX (f), 0, hzToX (f), (float) getHeight() - 20 }, dashes, 2, 1.2f);
    }

    void drawEq (Graphics& g, const dsp::EqParams& p) const
    {
        const double rate = processor.getRate();
        const auto bands = dsp::designEqBands (rate, p);
        Path curve;
        for (int x = 0; x <= getWidth(); x += 2)
        {
            const float f = xToHz ((float) x);
            double db = p.lowCutActive() ? dsp::lowCutResponseDb (f, p.lowCutHz) : 0.0;
            const double w = 2.0 * dsp::kPi * jmin ((double) f, rate * 0.499) / rate;
            for (const auto& b : bands)
                db += 10.0 * std::log10 (b.magnitudeSquared (w));
            const float y = gainToY ((float) jlimit (-40.0, 40.0, db));
            x == 0 ? curve.startNewSubPath (0, y) : curve.lineTo ((float) x, y);
        }
        const float alpha = p.on ? 1.0f : 0.3f;
        g.setColour (colour::text.withAlpha (alpha));
        g.strokePath (curve, PathStrokeType (2.0f));

        for (size_t i = 0; i < nodes.size(); ++i)
        {
            const auto c = position (i);
            const bool active = (int) i == hovered || (int) i == dragged;
            const bool flat = nodes[i].gain != nullptr ? std::abs (value (nodes[i].gain)) < 0.05f : ! p.lowCutActive();
            const auto dot = Rectangle<float> (active ? 16.0f : 12.0f, active ? 16.0f : 12.0f).withCentre (c);
            g.setColour (flat && ! active ? colour::raised : colour::glow.withAlpha (jmax (0.4f, alpha)));
            g.fillEllipse (dot);
            g.setColour (colour::text.withAlpha (alpha));
            g.drawEllipse (dot, 1.6f);

            if (active)
                drawReadout (g, i, c);
        }
    }

    void drawReadout (Graphics& g, size_t i, Point<float> at) const
    {
        const auto& n = nodes[i];
        String t = String (n.name) + "   " + processor.state.getParameter (n.freq)->getCurrentValueAsText();
        for (auto* pid : { n.gain, n.q })
            if (pid != nullptr)
                t << "   " << (pid == n.q ? "Q " : "") << processor.state.getParameter (pid)->getCurrentValueAsText();

        const int w = 30 + (int) GlyphArrangement::getStringWidth (font (13.0f), t);
        const auto box = Rectangle<int> (w, 24).withCentre (at.toInt().translated (0, at.y < 50 ? 26 : -26))
                                               .constrainedWithin (getLocalBounds().reduced (6));
        g.setColour (colour::back.withAlpha (0.92f));
        g.fillRoundedRectangle (box.toFloat(), 5.0f);
        drawLabel (g, t, box, Justification::centred, colour::text);
    }

    MasterProcessor& processor;
    juce::dsp::FFT fft { order };
    juce::dsp::WindowingFunction<float> window { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, 2 * fftSize> fftData {};
    Curve pre, post;
    bool showCrossovers = false;
    int hovered = -1, dragged = -1;
};
} // namespace kwad::ui
