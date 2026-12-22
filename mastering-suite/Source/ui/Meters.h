#pragma once
#include "../PluginProcessor.h"
#include "Look.h"

namespace kwad::ui
{
/** Peak meter with a slow fall-back. */
struct Ballistics
{
    float db = -100.0f;
    void feed (std::atomic<float>& source)
    {
        const float now = Decibels::gainToDecibels (source.exchange (0.0f), -100.0f);
        db = jmax (now, db - 1.2f);
    }
};

/** Loudness figures, target matching, level meters and stereo correlation. */
class LoudnessColumn final : public Component
{
public:
    explicit LoudnessColumn (MasterProcessor& p) : processor (p)
    {
        reset.onClick = [this] { processor.resetMeters(); };
        reset.setTooltip ("Starts the loudness and true-peak readings again. This also happens each time playback starts.");
        addAndMakeVisible (reset);

        target.setSliderStyle (Slider::LinearHorizontal);
        styleTextBox (target);
        target.setTextBoxStyle (Slider::TextBoxRight, false, 72, 20);
        target.setTitle ("Target loudness");
        target.setTooltip ("The loudness that Match aims for. Streaming services play everything back at around -14 LUFS.");
        addAndMakeVisible (target);
        targetAttachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (processor.state, id::target, target);

        match.setTooltip ("Play the loudest part of the song, press once to measure, then again to set the limiter gain for your target.");
        match.onClick = [this]
        {
            if (processor.isLearning()) message = processor.finishLearning();
            else                        processor.startLearning();
            update();
        };
        addAndMakeVisible (match);
        update();
    }

    void update()
    {
        auto& t = processor.telemetry();
        inL.feed (t.inPeakL);   inR.feed (t.inPeakR);
        outL.feed (t.outPeakL); outR.feed (t.outPeakR);
        gr = jmax (t.limiterGr.load(), gr - 0.6f);

        const bool learning = processor.isLearning();
        match.setToggleState (learning, dontSendNotification);
        match.setButtonText (learning ? "Set gain" : "Match target");
        if (learning)
        {
            const float s = t.learnSeconds;
            match.setEnabled (s >= MasterProcessor::minLearnSeconds);
            message = s < 0.1f ? "Listening. Play the loudest part."
                               : "Measured " + formatLevel (t.learnLufs) + " LUFS over " + String (roundToInt (s)) + " s";
        }
        else
            match.setEnabled (true);
        repaint();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 12);
        reset.setBounds (r.getRight() - 56, r.getY() - 2, 56, 22);
        r.removeFromTop (statsHeight);
        target.setBounds (r.removeFromTop (24).withTrimmedLeft (42));
        r.removeFromTop (6);
        match.setBounds (r.removeFromTop (28));
    }

    void paint (Graphics& g) override
    {
        g.setColour (colour::panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);

        auto& t = processor.telemetry();
        auto r = getLocalBounds().reduced (14, 12);
        auto stats = r.removeFromTop (statsHeight);

        drawLabel (g, "Integrated", stats.removeFromTop (18), Justification::centredLeft);
        auto big = stats.removeFromTop (50);
        const auto figure = formatLevel (t.integrated);
        g.setFont (font (46.0f, true));
        g.setColour (colour::text);
        g.drawText (figure, big, Justification::centredLeft, false);
        big.removeFromLeft ((int) GlyphArrangement::getStringWidth (font (46.0f, true), figure) + 8);
        drawLabel (g, "LUFS", big.withTrimmedBottom (9), Justification::bottomLeft);

        const float tp = Decibels::gainToDecibels (t.truePeak.load(), -100.0f);
        const float ceiling = processor.state.getRawParameterValue (id::lim_ceil)->load();
        auto row = stats.removeFromTop (44);
        const int half = row.getWidth() / 2;
        drawStat (g, "Short-term", formatLevel (t.shortTerm), row.removeFromLeft (half));
        drawStat (g, "Momentary", formatLevel (t.momentary), row);
        row = stats.removeFromTop (44);
        drawStat (g, "True peak", formatLevel (tp), row.removeFromLeft (half), tp > jmax (-0.05f, ceiling + 0.35f) ? colour::hot : colour::text);
        drawStat (g, "Range", t.range.load() > 0.05f ? String (t.range.load(), 1) + " LU" : formatLevel (-100), row);

        drawLabel (g, "Target", r.removeFromTop (24), Justification::centredLeft);
        r.removeFromTop (6 + 28);
        drawLabel (g, message, r.removeFromTop (24), Justification::centred, colour::dim, 12.0f);
        r.removeFromTop (4);

        drawCorrelation (g, r.removeFromBottom (36), t.correlation);
        r.removeFromBottom (8);
        drawMeters (g, r);
    }

private:
    static constexpr int statsHeight = 170;
    static constexpr float bottomDb = -48.0f, upperDb = 6.0f;

    static void drawStat (Graphics& g, const String& name, const String& value, Rectangle<int> area, Colour c = colour::text)
    {
        drawLabel (g, name, area.removeFromTop (16), Justification::centredLeft, colour::dim, 12.0f);
        drawLabel (g, value, area.removeFromTop (22), Justification::centredLeft, c, 18.0f, true);
    }

    static float yFor (float db, Rectangle<float> bar)
    {
        return jmap (jlimit (bottomDb, upperDb, db), bottomDb, upperDb, bar.getBottom(), bar.getY());
    }

    static void drawBar (Graphics& g, Rectangle<float> bar, float db)
    {
        g.setColour (colour::raised);
        g.fillRoundedRectangle (bar, 2.0f);
        const auto lit = bar.withTop (yFor (db, bar));
        g.setGradientFill (ColourGradient::vertical (colour::glow, yFor (0, bar), colour::ember.darker (0.5f), bar.getBottom()));
        g.fillRoundedRectangle (lit, 2.0f);
        if (db > 0.0f)
        {
            g.setColour (colour::hot);
            g.fillRect (lit.withBottom (yFor (0, bar)));
        }
    }

    void drawMeters (Graphics& g, Rectangle<int> area) const
    {
        auto names = area.removeFromBottom (18);
        auto values = area.removeFromTop (18);
        const auto a = area.toFloat();
        constexpr float barW = 14.0f, gap = 3.0f, pairW = 2 * barW + gap;
        const float left = a.getX() + 26, middle = left + pairW + 26, right = a.getRight() - barW - 6;

        for (int db : { 0, -6, -12, -24, -36, -48 })
        {
            const float y = yFor ((float) db, a);
            g.setColour (colour::faint);
            g.setFont (font (11.0f));
            g.drawText (String (db), (int) a.getX() - 4, (int) y - 7, 24, 14, Justification::centredRight, false);
        }

        const auto pair = [&] (float x, const Ballistics& l, const Ballistics& r, const char* name)
        {
            drawBar (g, { x, a.getY(), barW, a.getHeight() }, l.db);
            drawBar (g, { x + barW + gap, a.getY(), barW, a.getHeight() }, r.db);
            const auto column = Rectangle<int> ((int) x - 12, 0, (int) pairW + 24, 18);
            drawLabel (g, name, column.withY (names.getY()), Justification::centred, colour::dim, 12.0f);
            const float top = jmax (l.db, r.db);
            drawLabel (g, formatLevel (top), column.withY (values.getY()), Justification::centred, top > 0 ? colour::hot : colour::text, 12.0f);
        };
        pair (left, inL, inR, "In");
        pair (middle, outL, outR, "Out");

        // Gain reduction hangs from the top.
        const Rectangle<float> bar { right, a.getY(), barW, a.getHeight() };
        g.setColour (colour::raised);
        g.fillRoundedRectangle (bar, 2.0f);
        g.setColour (colour::glow);
        g.fillRoundedRectangle (bar.withHeight (bar.getHeight() * jlimit (0.0f, 1.0f, gr / 18.0f)), 2.0f);
        const auto column = Rectangle<int> ((int) right - 24, 0, (int) barW + 36, 18);
        drawLabel (g, "Limit", column.withY (names.getY()), Justification::centred, colour::dim, 12.0f);
        drawLabel (g, gr > 0.05f ? String (-gr, 1) : String ("0.0"), column.withY (values.getY()), Justification::centred, colour::text, 12.0f);
        for (int db : { 3, 6, 9, 12, 15 })
        {
            const int y = roundToInt (bar.getY() + bar.getHeight() * (float) db / 18.0f);
            g.setColour (colour::faint);
            g.setFont (font (11.0f));
            g.drawText (String (db), (int) right - 26, y - 7, 20, 14, Justification::centredRight, false);
        }
    }

    static void drawCorrelation (Graphics& g, Rectangle<int> area, float c)
    {
        auto labels = area.removeFromTop (18);
        drawLabel (g, "Correlation", labels, Justification::centred, colour::dim, 12.0f);
        drawLabel (g, "-1", labels, Justification::centredLeft, colour::faint, 11.0f);
        drawLabel (g, "+1", labels, Justification::centredRight, colour::faint, 11.0f);
        const auto bar = area.toFloat().withHeight (8.0f).translated (0, 4);
        g.setColour (colour::raised);
        g.fillRoundedRectangle (bar, 4.0f);
        const float x = jmap (c, -1.0f, 1.0f, bar.getX() + 5, bar.getRight() - 5);
        g.setColour (c < 0 ? colour::hot : colour::glow);
        g.fillEllipse (Rectangle<float> (10, 10).withCentre ({ x, bar.getCentreY() }));
    }

    MasterProcessor& processor;
    TextButton reset { "Reset" }, match;
    Slider target;
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> targetAttachment;
    Ballistics inL, inR, outL, outR;
    float gr = 0;
    String message;
};

/** The last few seconds of gain reduction, hanging from the top over the output level. */
class History final : public Component
{
public:
    explicit History (float rangeDb) : range (rangeDb) {}

    void push (float reductionDb, float levelDb)
    {
        gr[pos] = reductionDb;
        level[pos] = levelDb;
        pos = (pos + 1) % size;
        repaint();
    }

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (colour::back);
        g.fillRoundedRectangle (r, 6.0f);

        const auto path = [&] (auto&& height, bool fromTop)
        {
            Path p;
            const float edge = fromTop ? r.getY() : r.getBottom();
            p.startNewSubPath (r.getX(), edge);
            for (size_t i = 0; i < size; ++i)
            {
                const float h = r.getHeight() * jlimit (0.0f, 1.0f, height ((pos + i) % size));
                p.lineTo (r.getWidth() * (float) i / (float) (size - 1), fromTop ? edge + h : edge - h);
            }
            p.lineTo (r.getRight(), edge);
            p.closeSubPath();
            return p;
        };

        g.setColour (colour::line);
        g.fillPath (path ([&] (size_t i) { return jmap (level[i], -48.0f, 6.0f, 0.0f, 1.0f); }, false));
        const auto reduction = path ([&] (size_t i) { return gr[i] / range; }, true);
        g.setColour (colour::ember.withAlpha (0.45f));
        g.fillPath (reduction);
        g.setColour (colour::glow);
        g.strokePath (reduction, PathStrokeType (1.4f));

        const float current = gr[(pos + size - 1) % size];
        drawLabel (g, "Gain reduction", getLocalBounds().reduced (10, 8), Justification::bottomLeft, colour::dim, 12.0f);
        drawLabel (g, (current > 0.05f ? String (-current, 1) : String ("0.0")) + " dB", getLocalBounds().reduced (10, 6), Justification::bottomRight, colour::text, 18.0f, true);
    }

private:
    static constexpr size_t size = 240;
    std::array<float, size> gr {}, level = [] { std::array<float, size> a; a.fill (-100.0f); return a; }();
    size_t pos = 0;
    float range;
};

/** Vectorscope: mono is a vertical line, wide material spreads sideways. */
class Scope final : public Component
{
public:
    explicit Scope (MasterProcessor& p) : processor (p) {}

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (colour::back);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (colour::line);
        const auto c = r.getCentre();
        const float radius = jmin (r.getWidth(), r.getHeight()) * 0.5f - 12.0f;
        g.drawLine (c.x - radius * 0.7f, c.y - radius * 0.7f, c.x + radius * 0.7f, c.y + radius * 0.7f);
        g.drawLine (c.x + radius * 0.7f, c.y - radius * 0.7f, c.x - radius * 0.7f, c.y + radius * 0.7f);
        g.drawEllipse (Rectangle<float> (radius * 2, radius * 2).withCentre (c), 1.0f);
        drawLabel (g, "L", Rectangle<int> (20, 16).withCentre ({ (int) (c.x - radius * 0.8f), (int) (c.y - radius * 0.8f) }), Justification::centred, colour::faint, 12.0f);
        drawLabel (g, "R", Rectangle<int> (20, 16).withCentre ({ (int) (c.x + radius * 0.8f), (int) (c.y - radius * 0.8f) }), Justification::centred, colour::faint, 12.0f);

        processor.scopeLeft.copyLatest (left.data(), count);
        processor.scopeRight.copyLatest (right.data(), count);
        g.setColour (colour::ember.withAlpha (0.55f));
        for (size_t i = 0; i < count; ++i)
        {
            const float mid = (left[i] + right[i]) * 0.5f, side = (left[i] - right[i]) * 0.5f;
            Point<float> v { -side, -mid };
            const float length = v.getDistanceFromOrigin();
            if (length < 1.0e-4f) continue;
            v *= std::sqrt (jmin (1.0f, length)) / length;       // lifts quiet detail
            g.fillRect (Rectangle<float> (1.6f, 1.6f).withCentre (c + v * radius));
        }
    }

private:
    static constexpr uint32_t count = 2048;
    std::array<float, count> left {}, right {};
    MasterProcessor& processor;
};

/** The saturator's transfer curve. */
class ShapeView final : public Component
{
public:
    explicit ShapeView (MasterProcessor& p) : processor (p) {}

    void paint (Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (colour::back);
        g.fillRoundedRectangle (r, 6.0f);
        const auto area = r.reduced (12);
        g.setColour (colour::line);
        g.drawLine (area.getX(), area.getCentreY(), area.getRight(), area.getCentreY());
        g.drawLine (area.getCentreX(), area.getY(), area.getCentreX(), area.getBottom());
        g.drawLine (area.getX(), area.getBottom(), area.getRight(), area.getY());

        const auto s = processor.currentParams().saturator;
        const float drive = dsp::dbToGain (s.driveDb), trim = dsp::dbToGain (s.trimDb);
        Path p;
        for (int i = 0; i <= 120; ++i)
        {
            const float x = (float) i / 60.0f - 1.0f;
            const float y = x + s.mix * (dsp::Saturator::shape (s.mode, x, drive) * trim - x);
            const Point<float> pt { area.getCentreX() + x * area.getWidth() * 0.5f, area.getCentreY() - jlimit (-1.0f, 1.0f, y) * area.getHeight() * 0.5f };
            i == 0 ? p.startNewSubPath (pt) : p.lineTo (pt);
        }
        g.setColour (s.on ? colour::ember : colour::faint);
        g.strokePath (p, PathStrokeType (2.4f, PathStrokeType::curved));
    }

private:
    MasterProcessor& processor;
};
} // namespace kwad::ui
