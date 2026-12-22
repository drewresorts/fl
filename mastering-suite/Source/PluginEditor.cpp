#include "PluginEditor.h"

namespace kwad
{
using namespace juce;
using namespace ui;

MasterEditor::Tab::Tab (MasterEditor& e, int index, const char* powerId, const String& name)
    : open (name), power (e.processor.state, powerId, name + " on", "Switches " + name + " on or off.")
{
    open.onClick = [&e, index] { e.showModule (index); };
    open.setLookAndFeel (&*tabLook);
    power.setLookAndFeel (&*powerLook);
    addAndMakeVisible (open);
    addAndMakeVisible (power);
}

MasterEditor::Tab::~Tab()
{
    open.setLookAndFeel (nullptr);
    power.setLookAndFeel (nullptr);
}

void MasterEditor::Tab::resized()
{
    open.setBounds (getLocalBounds());
    power.setBounds (4, 0, 30, getHeight());
}

MasterEditor::MasterEditor (MasterProcessor& p)
    : AudioProcessorEditor (p), processor (p),
      gainMatch (p.state, id::match, "Gain match", "Plays the master at the loudness of the unprocessed mix, so you compare tone and not volume. Ignored when you export."),
      bypass (p.state, id::bypass, "Bypass", "Hear the unprocessed mix."),
      graph (p), loudness (p)
{
    canvas.setLookAndFeel (&look);
    addAndMakeVisible (canvas);

    const auto& all = factoryPresets();
    for (size_t i = 0; i < all.size(); ++i)
        presets.addItem (all[i].name, (int) i + 1);
    presets.setTitle ("Preset");
    presets.setTooltip ("Starting points for different styles. Loading one keeps your input trim.");
    presets.onChange = [this]
    {
        if (presets.getSelectedId() > 0)
            processor.loadPreset (presets.getSelectedId() - 1);
    };
    compare.setTooltip ("Switches between two complete sets of settings.");
    compare.onClick = [this] { processor.switchComparison(); refresh(); };

    for (auto* c : std::initializer_list<Component*> { &presets, &compare, &gainMatch, &bypass, &graph, &loudness })
        canvas.addAndMakeVisible (c);

    const std::pair<const char*, const char*> modules[] = { { id::eq_on, "EQ" }, { id::glue_on, "Glue" }, { id::mb_on, "Multiband" },
                                                            { id::img_on, "Image" }, { id::sat_on, "Saturate" }, { id::lim_on, "Limit" } };
    for (const auto& m : modules)
        canvas.addAndMakeVisible (tabs.add (new Tab (*this, tabs.size(), m.first, m.second)));

    panels.add (new EqPanel (p));
    panels.add (new GluePanel (p));
    panels.add (new MultibandPanel (p));
    panels.add (new ImagePanel (p));
    panels.add (new SaturatorPanel (p));
    panels.add (new LimiterPanel (p));
    for (auto* panel : panels)
        canvas.addChildComponent (panel);

    canvas.setSize (width, height);
    constexpr int pad = 16, left = 764, top = 60;
    auto header = Rectangle<int> (pad, 14, width - 2 * pad, 32);
    bypass.setBounds (header.removeFromRight (76));
    header.removeFromRight (8);
    gainMatch.setBounds (header.removeFromRight (100));
    header.removeFromRight (8);
    compare.setBounds (header.removeFromRight (64));
    presets.setBounds (Rectangle<int> (250, 14, 230, 32));

    graph.setBounds (pad, top, left, 256);
    loudness.setBounds (pad + left + 14, top, width - 2 * pad - left - 14, height - top - pad);

    auto strip = Rectangle<int> (pad, top + 256 + 12, left, 40);
    const int gap = 6, w = (left - gap * 5) / 6;
    for (auto* t : tabs)
    {
        t->setBounds (strip.removeFromLeft (w));
        strip.removeFromLeft (gap);
    }
    const int y = top + 256 + 12 + 40 + 10;
    for (auto* panel : panels)
        panel->setBounds (pad, y, left, height - y - pad);

    showModule (0);
    refresh();

    const double scale = processor.state.state.getProperty ("scale", 1.0);    // read first: the calls below resize
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) width / height);
    setResizeLimits (width * 3 / 4, height * 3 / 4, width * 2, height * 2);
    setSize (roundToInt (width * scale), roundToInt (height * scale));
    startTimerHz (30);
}

MasterEditor::~MasterEditor()
{
    stopTimer();
    processor.setSolo (-1);
    processor.cancelLearning();
    canvas.setLookAndFeel (nullptr);
}

void MasterEditor::showModule (int index)
{
    if (index != current)
        processor.setSolo (-1);         // the button that turns it off is about to disappear
    current = index;
    for (int i = 0; i < panels.size(); ++i)
    {
        panels[i]->setVisible (i == index);
        tabs[i]->open.setToggleState (i == index, dontSendNotification);
    }
    graph.setShowCrossovers (index == 2 || index == 3);
}

void MasterEditor::refresh()
{
    graph.update();
    loudness.update();
    panels[current]->update();
    compare.setButtonText (processor.isShowingB() ? "A / [B]" : "[A] / B");

    const auto name = processor.getPresetName();
    if (presets.getText() != name)
        presets.setText (name, dontSendNotification);
}

void MasterEditor::resized()
{
    const float scale = (float) getWidth() / (float) width;
    canvas.setTransform (AffineTransform::scale (scale));
    processor.state.state.setProperty ("scale", scale, nullptr);
}

void MasterEditor::paint (Graphics& g) { g.fillAll (colour::back); }

void MasterEditor::Canvas::paint (Graphics& g)
{
    g.fillAll (colour::back);
    g.setGradientFill ({ colour::ember.withAlpha (0.13f), 120, -40, colour::ember.withAlpha (0.0f), 120, 90, true });
    g.fillRect (0, 0, width, 120);
    g.setFont (font (22.0f, true));
    g.setColour (colour::text);
    g.drawText ("Kwad", 18, 14, 70, 32, Justification::centredLeft, false);
    g.setColour (colour::ember);
    g.drawText ("Master", 18 + (int) GlyphArrangement::getStringWidth (font (22.0f, true), "Kwad "), 14, 100, 32, Justification::centredLeft, false);
}
} // namespace kwad
