#pragma once
#include "Meters.h"

namespace kwad::ui
{
/** Base for the per-module control panels under the graph. */
class Panel : public Component
{
public:
    explicit Panel (MasterProcessor& p) : processor (p) {}
    virtual void update() {}

    void paint (Graphics& g) override
    {
        g.setColour (colour::panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
    }

protected:
    static constexpr int margin = 14, bigKnob = 104, smallKnob = 88;

    Knob& knob (const char* pid, const String& label, const String& help = {})
    {
        auto* k = knobs.add (new Knob (processor.state, pid, label, help));
        addAndMakeVisible (k);
        return *k;
    }

    static void place (Component& c, Rectangle<int> cell, int w, int h) { c.setBounds (cell.withSizeKeepingCentre (jmin (w, cell.getWidth()), h)); }

    MasterProcessor& processor;
    OwnedArray<Knob> knobs;
};

class EqPanel final : public Panel
{
public:
    explicit EqPanel (MasterProcessor& p) : Panel (p)
    {
        columns = {{ { "Input",      &knob (id::in_gain, "Trim", "Level going into the whole chain."), nullptr, nullptr },
                     { "Low cut",    &knob (id::eq_cut, "Frequency", "Removes rumble below this point, at 24 dB per octave."), nullptr, nullptr },
                     { "Low shelf",  &knob (id::eq_ls_g, "Gain"), &knob (id::eq_ls_f, "Freq"), nullptr },
                     { "Low mid",    &knob (id::eq_lm_g, "Gain"), &knob (id::eq_lm_f, "Freq"), &knob (id::eq_lm_q, "Q") },
                     { "High mid",   &knob (id::eq_hm_g, "Gain"), &knob (id::eq_hm_f, "Freq"), &knob (id::eq_hm_q, "Q") },
                     { "High shelf", &knob (id::eq_hs_g, "Gain"), &knob (id::eq_hs_f, "Freq"), nullptr } }};
    }

    void resized() override
    {
        for (size_t i = 0; i < columns.size(); ++i)
        {
            auto c = column ((int) i).withTrimmedTop (22);
            columns[i].main->setBounds (c.removeFromTop (116).withSizeKeepingCentre (jmin (108, c.getWidth()), 112));
            c.removeFromTop (6);
            const auto small = c.removeFromTop (smallKnob);
            if (columns[i].b != nullptr)
            {
                columns[i].a->setBounds (small.withWidth (small.getWidth() / 2));
                columns[i].b->setBounds (small.withTrimmedLeft (small.getWidth() / 2));
            }
            else if (columns[i].a != nullptr)
                place (*columns[i].a, small, 70, smallKnob);
        }
    }

    void paint (Graphics& g) override
    {
        Panel::paint (g);
        for (size_t i = 0; i < columns.size(); ++i)
        {
            const auto c = column ((int) i);
            drawLabel (g, columns[i].name, c.withHeight (18), Justification::centred, colour::text, 14.0f, true);
            if (i > 0)
            {
                g.setColour (colour::line);
                g.drawVerticalLine (c.getX() - 1, (float) margin, (float) (getHeight() - margin));
            }
        }
    }

private:
    struct Column { const char* name; Knob* main; Knob* a; Knob* b; };
    Rectangle<int> column (int i) const
    {
        const auto r = getLocalBounds().reduced (6, margin);
        const int w = r.getWidth() / 6;
        return { r.getX() + i * w, r.getY(), w, r.getHeight() };
    }
    std::array<Column, 6> columns;
};

class GluePanel final : public Panel
{
public:
    explicit GluePanel (MasterProcessor& p) : Panel (p)
    {
        knob (id::glue_thr, "Threshold", "Lower it until the loud parts show 1 to 3 dB of reduction.");
        knob (id::glue_ratio, "Ratio");
        knob (id::glue_gain, "Makeup");
        knob (id::glue_mix, "Mix", "Blends in the uncompressed signal.");
        knob (id::glue_att, "Attack", "Slower settings let drum hits through.");
        knob (id::glue_rel, "Release", "Not used while auto release is on.");
        knob (id::glue_sc, "Bass filter", "Bass below this point does not trigger the compressor.");
        addAndMakeVisible (autoRelease);
        addAndMakeVisible (history);
    }

    void update() override
    {
        history.push (processor.telemetry().glueGr, processor.telemetry().momentary);
        knobs[5]->setAlpha (autoRelease.getToggleState() ? 0.4f : 1.0f);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (margin);
        history.setBounds (r.removeFromRight (280));
        r.removeFromRight (margin);
        auto top = r.removeFromTop (r.getHeight() / 2);
        const int w = r.getWidth() / 4;
        for (int i = 0; i < 4; ++i) place (*knobs[i], top.removeFromLeft (w), 100, bigKnob);
        for (int i = 4; i < 7; ++i) place (*knobs[i], r.removeFromLeft (w), 100, bigKnob);
        autoRelease.setBounds (r.withSizeKeepingCentre (104, 28));
    }

private:
    Switch autoRelease { processor.state, id::glue_auto, "Auto release", "Recovers fast after single hits and slowly after long loud passages." };
    History history { 12.0f };
};

/** Solo is for listening only: it is never saved and never exported. */
class SoloButton final : public TextButton
{
public:
    SoloButton (MasterProcessor& p, int bandIndex) : TextButton ("Solo"), processor (p), band (bandIndex)
    {
        setTooltip ("Listen to this band alone. Ignored when you export.");
        onClick = [this] { processor.setSolo (processor.getSolo() == band ? -1 : band); };
    }
    void update() { setToggleState (processor.getSolo() == band, dontSendNotification); }

private:
    MasterProcessor& processor;
    int band;
};

class MultibandPanel final : public Panel
{
public:
    explicit MultibandPanel (MasterProcessor& p) : Panel (p)
    {
        for (size_t b = 0; b < 3; ++b)
        {
            knob (id::mb_thr[b], "Threshold");
            knob (id::mb_gain[b], "Gain");
            knob (id::mb_ratio[b], "Ratio");
            knob (id::mb_att[b], "Attack");
            knob (id::mb_rel[b], "Release");
            addAndMakeVisible (solo.add (new SoloButton (p, (int) b)));
        }
        knob (id::xo_low, "Split");
        knob (id::xo_high, "Split");
    }

    void update() override
    {
        for (auto* s : solo) s->update();
        for (size_t b = 0; b < 3; ++b) gr[b] = processor.telemetry().bandGr[b];
        repaint();
    }

    void resized() override
    {
        for (int b = 0; b < 3; ++b)
        {
            auto c = band (b);
            solo[b]->setBounds (c.removeFromTop (24).removeFromRight (50).withHeight (22));
            c.removeFromTop (14);
            auto top = c.removeFromTop (bigKnob);
            auto* k = knobs.begin() + b * 5;
            place (*k[0], top.removeFromLeft (top.getWidth() / 2), 100, bigKnob);
            place (*k[1], top, 100, bigKnob);
            c.removeFromTop (4);
            auto low = c.removeFromTop (smallKnob);
            const int w = low.getWidth() / 3;
            for (int i = 2; i < 5; ++i) k[i]->setBounds (low.removeFromLeft (w));
        }
        for (int i = 0; i < 2; ++i)
            place (*knobs[15 + i], Rectangle<int> (band (i).getRight(), 0, splitWidth, getHeight()), 72, smallKnob);
    }

    void paint (Graphics& g) override
    {
        Panel::paint (g);
        const char* names[] = { "Low", "Mid", "High" };
        for (int b = 0; b < 3; ++b)
        {
            auto c = band (b);
            auto head = c.removeFromTop (22);
            drawLabel (g, names[b], head, Justification::centredLeft, colour::text, 14.0f, true);
            const float amount = gr[(size_t) b];
            drawLabel (g, amount > 0.05f ? String (-amount, 1) + " dB" : String(), head.withTrimmedRight (60), Justification::centredRight, colour::glow);
            const auto bar = c.removeFromTop (10).toFloat().withTrimmedTop (6);
            g.setColour (colour::raised);
            g.fillRoundedRectangle (bar, 2.0f);
            g.setColour (colour::glow);
            g.fillRoundedRectangle (bar.withLeft (bar.getRight() - bar.getWidth() * jlimit (0.0f, 1.0f, amount / 12.0f)), 2.0f);
        }
    }

private:
    static constexpr int splitWidth = 76;
    Rectangle<int> band (int i) const
    {
        const auto r = getLocalBounds().reduced (margin);
        const int w = (r.getWidth() - 2 * splitWidth) / 3;
        return { r.getX() + i * (w + splitWidth), r.getY(), w, r.getHeight() };
    }
    OwnedArray<SoloButton> solo;
    std::array<float, 3> gr {};
};

class ImagePanel final : public Panel
{
public:
    explicit ImagePanel (MasterProcessor& p) : Panel (p), scope (p)
    {
        const char* names[] = { "Low width", "Mid width", "High width" };
        const char* help[] = { "0 % makes the bass mono, which keeps it solid on club systems and vinyl.", "100 % leaves the band as it is.", "A little above 100 % adds air. Watch that correlation stays above zero." };
        for (size_t b = 0; b < 3; ++b)
        {
            knob (id::width[b], names[b], help[b]);
            addAndMakeVisible (solo.add (new SoloButton (p, (int) b)));
        }
        knob (id::xo_low, "Split", "Shared with the multiband compressor.");
        knob (id::xo_high, "Split", "Shared with the multiband compressor.");
        addAndMakeVisible (scope);
    }

    void update() override
    {
        for (auto* s : solo) s->update();
        scope.repaint();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (margin);
        scope.setBounds (r.removeFromRight (r.getHeight()));
        r.removeFromRight (margin);
        const int split = 76, w = (r.getWidth() - 2 * split) / 3;
        for (int i = 0; i < 3; ++i)
        {
            auto c = r.removeFromLeft (w);
            place (*knobs[i], c.translated (0, -14), 120, 130);
            solo[i]->setBounds (c.withSizeKeepingCentre (56, 24).translated (0, 74));
            if (i < 2) place (*knobs[3 + i], r.removeFromLeft (split).translated (0, -4), 72, smallKnob);
        }
    }

private:
    OwnedArray<SoloButton> solo;
    Scope scope;
};

class SaturatorPanel final : public Panel
{
public:
    explicit SaturatorPanel (MasterProcessor& p) : Panel (p), view (p)
    {
        knob (id::sat_drive, "Drive", "Quiet parts keep their level, so you hear the tone change and not just more volume.");
        knob (id::sat_mix, "Mix");
        knob (id::sat_trim, "Trim");
        addAndMakeVisible (mode);
        addAndMakeVisible (view);
    }

    void update() override { view.repaint(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (margin);
        view.setBounds (r.removeFromRight (r.getHeight()));
        r.removeFromRight (margin);
        mode.setBounds (r.removeFromTop (52).withSizeKeepingCentre (270, 30));
        const int w = r.getWidth() / 3;
        for (int i = 0; i < 3; ++i) place (*knobs[i], r.removeFromLeft (w), 130, 136);
    }

private:
    Segments mode { processor.state, id::sat_mode, { "Smooth and rounded.", "Warmer, with even harmonics.", "Untouched until the peaks, then shaves them. Buys loudness before the limiter." } };
    ShapeView view;
};

class LimiterPanel final : public Panel
{
public:
    explicit LimiterPanel (MasterProcessor& p) : Panel (p)
    {
        knob (id::lim_gain, "Gain", "How hard the mix is pushed into the ceiling. This is your loudness control.");
        knob (id::lim_ceil, "Ceiling", "The master never goes above this. -1 dB is safe for streaming.");
        knob (id::lim_rel, "Release");
        for (auto* c : std::initializer_list<Component*> { &autoRelease, &truePeak, &dither, &history })
            addAndMakeVisible (c);
    }

    void update() override
    {
        auto& t = processor.telemetry();
        history.push (t.limiterGr, t.momentary);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (margin);
        history.setBounds (r.removeFromRight (280));
        r.removeFromRight (margin);
        auto bottom = r.removeFromBottom (64);
        const int w = r.getWidth() / 3;
        for (int i = 0; i < 3; ++i) place (*knobs[i], r.removeFromLeft (w), 130, 136);
        auto left = bottom.removeFromLeft (bottom.getWidth() / 2).withTrimmedTop (22).withHeight (28);
        autoRelease.setBounds (left.removeFromLeft (left.getWidth() / 2 - 2));
        left.removeFromLeft (4);
        truePeak.setBounds (left);
        ditherLabel = bottom.withHeight (20);
        dither.setBounds (bottom.withTrimmedTop (22).withHeight (28).withTrimmedLeft (18));
        ditherLabel = ditherLabel.withTrimmedLeft (18);
    }

    void paint (Graphics& g) override
    {
        Panel::paint (g);
        drawLabel (g, "Dither", ditherLabel, Justification::centred);
    }

private:
    Switch autoRelease { processor.state, id::lim_auto, "Auto release", "Lets go slowly after long loud passages, which avoids pumping." };
    Switch truePeak    { processor.state, id::lim_tp, "True peak", "Also catches peaks that appear between samples when the file is played back or encoded." };
    Segments dither    { processor.state, id::dither, { "For 32-bit float export, or if you use FL Studio's own dithering.", "Only when you export a 16-bit WAV.", "Only when you export a 24-bit WAV." } };
    History history { 12.0f };
    Rectangle<int> ditherLabel;
};
} // namespace kwad::ui
