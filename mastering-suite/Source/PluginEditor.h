#pragma once
#include "ui/Graph.h"
#include "ui/Panels.h"

namespace kwad
{
class MasterEditor final : public juce::AudioProcessorEditor,
                           private juce::Timer
{
public:
    explicit MasterEditor (MasterProcessor&);
    ~MasterEditor() override;

    void resized() override;
    void paint (juce::Graphics&) override;

    /** 0 EQ, 1 glue, 2 multiband, 3 image, 4 saturator, 5 limiter. */
    void showModule (int index);
    /** One display frame. The timer calls this; tests call it directly. */
    void refresh();

    static constexpr int width = 1040, height = 668;

private:
    void timerCallback() override { refresh(); }

    /** Everything is laid out at a fixed size here and scaled as one to fit the window. */
    struct Canvas final : juce::Component
    {
        explicit Canvas (MasterEditor& e) : editor (e) {}
        void paint (juce::Graphics&) override;
        MasterEditor& editor;
    };

    /** A chain slot: click the name to open it, the light to switch it. */
    struct Tab final : juce::Component
    {
        Tab (MasterEditor&, int index, const char* powerId, const juce::String& name);
        ~Tab() override;
        void resized() override;
        juce::SharedResourcePointer<ui::PowerLook> powerLook;
        juce::SharedResourcePointer<ui::TabLook> tabLook;
        juce::TextButton open;
        ui::Switch power;
    };

    MasterProcessor& processor;
    ui::Look look;
    Canvas canvas { *this };
    juce::ComboBox presets;
    juce::TextButton compare;
    ui::Switch gainMatch, bypass;
    ui::Graph graph;
    ui::LoudnessColumn loudness;
    juce::OwnedArray<Tab> tabs;
    juce::OwnedArray<ui::Panel> panels;
    juce::TooltipWindow tooltips { &canvas, 600 };
    int current = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterEditor)
};
} // namespace kwad
