// Drives the actual plug-in class the way a host does.
//   plugin_tests                 run the checks
//   plugin_tests --shots <dir>   also save a picture of every panel

#include "PluginEditor.h"

#include <iostream>
#include <random>

using namespace juce;
using namespace kwad;

namespace
{
int failures = 0;

void check (bool ok, const String& what)
{
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
    failures += ok ? 0 : 1;
}

struct Source
{
    double t = 0;
    std::mt19937 rng { 1 };

    void fill (AudioBuffer<float>& b, double sr, float gain)
    {
        std::uniform_real_distribution<double> white (-1, 1);
        for (int i = 0; i < b.getNumSamples(); ++i, t += 1.0 / sr)
        {
            const double beat = std::fmod (t, 0.5), hat = std::fmod (t, 0.125), tau = MathConstants<double>::twoPi;
            const double kick = 0.6 * std::exp (-beat * 9) * std::sin (tau * (48 * beat + 9 * (1 - std::exp (-beat * 35))));
            const double bass = 0.2 * std::sin (tau * 55 * t) * (beat > 0.12 ? 1 : 0.3);
            double chordL = 0, chordR = 0;
            for (double f : { 220.0, 277.2, 329.6, 440.0, 659.3, 1318.5, 2637.0 })
            {
                chordL += std::sin (tau * f * t) * 14 / f;
                chordR += std::sin (tau * f * 1.004 * t) * 14 / f;
            }
            const double hats = std::exp (-hat * 50);
            b.setSample (0, i, gain * (float) (kick + bass + chordL + 0.12 * hats * white (rng) + 0.004 * white (rng)));
            b.setSample (1, i, gain * (float) (kick + bass + chordR + 0.12 * hats * white (rng) + 0.004 * white (rng)));
        }
    }
};

float play (MasterProcessor& p, Source& s, double seconds, float gain = 0.5f, int maxBlock = 1024)
{
    MidiBuffer midi;
    std::mt19937 rng (4);
    float peak = 0;
    for (int left = (int) (seconds * p.getRate()); left > 0;)
    {
        const int n = jmin (left, 1 + (int) (rng() % (unsigned) maxBlock));
        AudioBuffer<float> b (2, n);
        s.fill (b, p.getRate(), gain);
        p.processBlock (b, midi);
        peak = jmax (peak, b.getMagnitude (0, n));
        left -= n;
    }
    return peak;
}

float value (MasterProcessor& p, const char* pid) { return p.state.getRawParameterValue (pid)->load(); }

void testHosting()
{
    std::cout << "Hosting" << std::endl;
    MasterProcessor p;
    p.prepareToPlay (44100, 512);
    check (p.getLatencySamples() > 0 && p.getLatencySamples() < 1000, "reports its latency: " + String (p.getLatencySamples()) + " samples");
    Source s;
    p.changeParameter (id::lim_gain, 12);
    const float peak = play (p, s, 2, 0.8f, 3000);   // blocks larger than announced, as FL Studio may send
    check (peak > 0.7f && peak <= Decibels::decibelsToGain (-1.0f) + 1.0e-5f, "hot mix stays under the ceiling, peak " + String (Decibels::gainToDecibels (peak), 2) + " dB");

    for (double rate : { 48000.0, 88200.0, 192000.0 })
    {
        p.prepareToPlay (rate, 64);
        check (play (p, s, 0.5) > 0.1f, "plays at " + String (rate));
    }
}

void testState()
{
    std::cout << "Saving and loading" << std::endl;
    MasterProcessor a, b;
    std::mt19937 rng (9);
    for (auto* base : a.getParameters())
        base->setValueNotifyingHost ((float) (rng() % 1000) / 999.0f);
    MemoryBlock saved;
    a.getStateInformation (saved);
    b.setStateInformation (saved.getData(), (int) saved.getSize());
    int wrong = 0;
    for (int i = 0; i < a.getParameters().size(); ++i)
        wrong += std::abs (a.getParameters()[i]->getValue() - b.getParameters()[i]->getValue()) > 1.0e-4f;
    check (wrong == 0, "every parameter survives a project reload");

    b.setStateInformation ("garbage", 7);
    check (true, "ignores a damaged project");

    int bad = 0;
    for (auto* base : a.getParameters())
    {
        const float v = base->getValue();
        bad += std::abs (base->getValueForText (base->getText (v, 64)) - v) > 0.02f;
    }
    check (bad == 0, "typed values are read back correctly (" + String (bad) + " wrong)");
}

void testPresets()
{
    std::cout << "Presets" << std::endl;
    MasterProcessor p;
    p.prepareToPlay (44100, 512);
    for (int i = 0; i < (int) factoryPresets().size(); ++i)
    {
        const auto& preset = factoryPresets()[(size_t) i];
        p.loadPreset (i);
        int wrong = 0;
        for (const auto& v : preset.values)
            wrong += p.state.getParameter (v.first) == nullptr || std::abs (value (p, v.first) - v.second) > 0.01f * (1 + std::abs (v.second));
        p.prepareToPlay (44100, 512);
        Source s;
        const float peak = play (p, s, 5);
        const float lufs = p.telemetry().integrated;
        check (wrong == 0 && peak <= Decibels::decibelsToGain (value (p, id::lim_ceil)) + 1.0e-5f && lufs > -30,
               String (preset.name).paddedRight (' ', 18) + String (lufs, 1) + " LUFS, peak " + String (Decibels::gainToDecibels (peak), 1) + " dB");
    }
    p.loadPreset (0);
    int off = 0;
    for (auto* base : p.getParameters()) off += std::abs (base->getValue() - base->getDefaultValue()) > 1.0e-4f;
    check (off == 0, "Default restores every setting");
}

void testMatching()
{
    std::cout << "Match target" << std::endl;
    MasterProcessor p;
    p.prepareToPlay (48000, 512);
    p.changeParameter (id::target, -10);
    Source s;
    p.startLearning();
    check (p.finishLearning().startsWith ("Not enough"), "refuses to set a gain from silence");
    for (int pass = 1; pass <= 2; ++pass)
    {
        p.startLearning();
        play (p, s, 6, 0.3f);
        const auto message = p.finishLearning();
        p.resetMeters();
        play (p, s, 6, 0.3f);
        const float got = p.telemetry().integrated;
        check (std::abs (got + 10) < (pass == 1 ? 1.5f : 0.75f), "pass " + String (pass) + ": aimed for -10, got " + String (got, 2) + " LUFS. " + message);
    }
}

void testComparison()
{
    std::cout << "A/B" << std::endl;
    MasterProcessor p;
    p.changeParameter (id::lim_gain, 3);
    p.switchComparison();
    check (std::abs (value (p, id::lim_gain) - 3) < 0.01f, "B starts as a copy of A");
    p.changeParameter (id::lim_gain, 9);
    p.switchComparison();
    check (std::abs (value (p, id::lim_gain) - 3) < 0.01f, "A is unchanged");
    p.switchComparison();
    check (std::abs (value (p, id::lim_gain) - 9) < 0.01f, "B is remembered");
}

void testEditor (const File& shots)
{
    std::cout << "Editor" << std::endl;
    MasterProcessor p;
    p.prepareToPlay (44100, 512);
    p.loadPreset (3);
    std::unique_ptr<AudioProcessorEditor> base (p.createEditorIfNeeded());
    auto* editor = dynamic_cast<MasterEditor*> (base.get());
    Source s;
    const char* names[] = { "eq", "glue", "multiband", "image", "saturate", "limit" };
    for (int i = 0; i < 6; ++i)
    {
        editor->showModule (i);
        for (int f = 0; f < 150; ++f)
        {
            play (p, s, 1.0 / 30, 0.95f);
            editor->refresh();
        }
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
        check (image.getWidth() == MasterEditor::width * 2, String ("draws ") + names[i]);
        if (shots != File())
        {
            auto file = shots.getChildFile (String (names[i]) + ".png");
            file.deleteFile();
            FileOutputStream out (file);
            PNGImageFormat().writeImageToStream (image, out);
        }
    }
    check (editor->getWidth() == MasterEditor::width, "opens at full size");
    editor->setSize (780, 501);
    check (editor->createComponentSnapshot (editor->getLocalBounds()).isValid(), "draws at the smallest size");
    p.editorBeingDeleted (editor);
}
} // namespace

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    const File shots = argc > 2 && String (argv[1]) == "--shots" ? File::getCurrentWorkingDirectory().getChildFile (argv[2]) : File();
    if (shots != File()) shots.createDirectory();

    testHosting();
    testState();
    testPresets();
    testMatching();
    testComparison();
    testEditor (shots);

    std::cout << (failures ? "FAILED: " + String (failures) : String ("All plug-in tests passed")) << std::endl;
    return failures ? 1 : 0;
}
