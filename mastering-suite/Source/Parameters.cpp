#include "Parameters.h"

namespace kwad
{
using namespace juce;

namespace
{
String formatHz (float v)
{
    return v < 1000.0f ? String (roundToInt (v)) + " Hz" : String (v / 1000.0f, v < 10000.0f ? 2 : 1) + " kHz";
}

float parseHz (const String& text)
{
    const auto v = text.getFloatValue();
    return text.containsIgnoreCase ("k") ? v * 1000.0f : v;
}

String formatMs (float v)
{
    return v >= 1000.0f ? String (v / 1000.0f, 2) + " s" : String (v, v < 10.0f ? 1 : 0) + " ms";
}

float parseMs (const String& text)
{
    const auto v = text.getFloatValue();
    return text.containsIgnoreCase ("s") && ! text.containsIgnoreCase ("ms") ? v * 1000.0f : v;
}

/** Equal knob travel per octave. */
NormalisableRange<float> logRange (float lo, float hi)
{
    return { lo, hi,
             [] (float a, float b, float t) { return jlimit (a, b, a * std::pow (b / a, t)); },
             [] (float a, float b, float v) { return std::log (jlimit (a, b, v) / a) / std::log (b / a); },
             [] (float a, float b, float v) { return jlimit (a, b, v); } };
}

// JUCE's own versions report whatever in-between value the host last sent. These
// report the setting in force, so automation and a reloaded project agree.
struct SwitchParameter final : AudioParameterBool
{
    using AudioParameterBool::AudioParameterBool;
    float getValue() const override { return get() ? 1.0f : 0.0f; }
};

struct ChoiceParameter final : AudioParameterChoice
{
    using AudioParameterChoice::AudioParameterChoice;
    float getValue() const override { return convertTo0to1 ((float) getIndex()); }
};

struct Builder
{
    AudioProcessorValueTreeState::ParameterLayout layout;

    using ToText = std::function<String (float, int)>;
    using FromText = std::function<float (const String&)>;

    void number (const char* pid, const String& name, NormalisableRange<float> range, float def, ToText to, FromText from)
    {
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { pid, 1 }, name, std::move (range), def,
                        AudioParameterFloatAttributes().withStringFromValueFunction (std::move (to))
                                                       .withValueFromStringFunction (std::move (from))));
    }

    void db (const char* pid, const String& name, float lo, float hi, float def, const String& unit = " dB")
    {
        const bool bipolar = lo < 0 && hi > 0;
        number (pid, name, { lo, hi, 0.1f }, def,
                [=] (float v, int) { return (bipolar && v > 0.04f ? "+" : "") + String (std::abs (v) < 0.05f ? 0.0f : v, 1) + unit; },
                [] (const String& t) { return t.getFloatValue(); });
    }

    void hz (const char* pid, const String& name, float lo, float hi, float def)
    {
        number (pid, name, logRange (lo, hi), def, [] (float v, int) { return formatHz (v); }, parseHz);
    }

    void ms (const char* pid, const String& name, float lo, float hi, float def)
    {
        number (pid, name, logRange (lo, hi), def, [] (float v, int) { return formatMs (v); }, parseMs);
    }

    void ratio (const char* pid, const String& name, float def)
    {
        number (pid, name, logRange (1.0f, 10.0f), def,
                [] (float v, int) { return String (v, 1) + ":1"; },
                [] (const String& t) { return t.getFloatValue(); });
    }

    void percent (const char* pid, const String& name, float hi, float def)
    {
        number (pid, name, { 0.0f, hi, 1.0f }, def,
                [] (float v, int) { return String (roundToInt (v)) + " %"; },
                [] (const String& t) { return t.getFloatValue(); });
    }

    void q (const char* pid, const String& name)
    {
        number (pid, name, logRange (0.2f, 8.0f), 0.8f,
                [] (float v, int) { return String (v, 2); },
                [] (const String& t) { return t.getFloatValue(); });
    }

    void toggle (const char* pid, const String& name, bool def)
    {
        layout.add (std::make_unique<SwitchParameter> (ParameterID { pid, 1 }, name, def));
    }

    void choice (const char* pid, const String& name, const StringArray& items, int def)
    {
        layout.add (std::make_unique<ChoiceParameter> (ParameterID { pid, 1 }, name, items, def));
    }
};
} // namespace

AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    Builder b;
    b.db (id::in_gain, "Input", -24, 24, 0);

    b.toggle (id::eq_on, "EQ On", true);
    b.number (id::eq_cut, "EQ Low Cut", logRange (dsp::EqParams::lowCutOffHz, 200.0f), dsp::EqParams::lowCutOffHz,
              [] (float v, int) { return v <= dsp::EqParams::lowCutOffHz + 0.05f ? String ("Off") : formatHz (v); },
              [] (const String& t) { return t.containsIgnoreCase ("off") ? dsp::EqParams::lowCutOffHz : parseHz (t); });
    b.hz (id::eq_ls_f, "EQ Low Shelf Freq", 30, 400, 90);
    b.db (id::eq_ls_g, "EQ Low Shelf Gain", -12, 12, 0);
    b.hz (id::eq_lm_f, "EQ Low Mid Freq", 80, 2000, 300);
    b.db (id::eq_lm_g, "EQ Low Mid Gain", -12, 12, 0);
    b.q  (id::eq_lm_q, "EQ Low Mid Q");
    b.hz (id::eq_hm_f, "EQ High Mid Freq", 600, 12000, 3000);
    b.db (id::eq_hm_g, "EQ High Mid Gain", -12, 12, 0);
    b.q  (id::eq_hm_q, "EQ High Mid Q");
    b.hz (id::eq_hs_f, "EQ High Shelf Freq", 3000, 18000, 10000);
    b.db (id::eq_hs_g, "EQ High Shelf Gain", -12, 12, 0);

    b.toggle (id::glue_on, "Glue On", false);
    b.db (id::glue_thr, "Glue Threshold", -40, 0, -18);
    b.ratio (id::glue_ratio, "Glue Ratio", 2);
    b.ms (id::glue_att, "Glue Attack", 0.1f, 100, 30);
    b.ms (id::glue_rel, "Glue Release", 20, 1000, 150);
    b.toggle (id::glue_auto, "Glue Auto Release", true);
    b.hz (id::glue_sc, "Glue Bass Filter", 20, 300, 90);
    b.db (id::glue_gain, "Glue Makeup", -6, 12, 0);
    b.percent (id::glue_mix, "Glue Mix", 100, 100);

    b.toggle (id::mb_on, "Multiband On", false);
    b.toggle (id::img_on, "Image On", false);
    b.hz (id::xo_low, "Crossover Low", 40, 500, 120);
    b.hz (id::xo_high, "Crossover High", 1000, 12000, 4000);

    const char* bandNames[] = { "Low ", "Mid ", "High " };
    const float attack[] = { 30, 15, 5 }, release[] = { 200, 120, 80 };
    for (size_t i = 0; i < 3; ++i)
    {
        const String n (bandNames[i]);
        b.db (id::mb_thr[i], n + "Threshold", -50, 0, -20);
        b.ratio (id::mb_ratio[i], n + "Ratio", 2);
        b.ms (id::mb_att[i], n + "Attack", 0.1f, 100, attack[i]);
        b.ms (id::mb_rel[i], n + "Release", 20, 1000, release[i]);
        b.db (id::mb_gain[i], n + "Gain", -12, 12, 0);
        b.percent (id::width[i], n + "Width", 200, 100);
    }

    b.toggle (id::sat_on, "Saturator On", false);
    b.choice (id::sat_mode, "Saturator Mode", { "Tape", "Tube", "Clip" }, 0);
    b.db (id::sat_drive, "Saturator Drive", 0, 18, 4);
    b.percent (id::sat_mix, "Saturator Mix", 100, 100);
    b.db (id::sat_trim, "Saturator Trim", -6, 6, 0);

    b.toggle (id::lim_on, "Limiter On", true);
    b.db (id::lim_gain, "Limiter Gain", 0, 24, 0);
    b.db (id::lim_ceil, "Limiter Ceiling", -6, 0, -1);
    b.ms (id::lim_rel, "Limiter Release", 10, 1000, 120);
    b.toggle (id::lim_auto, "Limiter Auto Release", true);
    b.toggle (id::lim_tp, "Limiter True Peak", true);

    b.choice (id::dither, "Dither", { "Off", "16-bit", "24-bit" }, 0);
    b.db (id::target, "Target Loudness", -24, -5, -14, " LUFS");
    b.toggle (id::match, "Gain Match", false);
    b.toggle (id::bypass, "Bypass", false);
    return std::move (b.layout);
}

ParameterReader::ParameterReader (AudioProcessorValueTreeState& s)
{
    const auto get = [&s] (const char* pid)
    {
        auto* v = s.getRawParameterValue (pid);
        jassert (v != nullptr);
        return v;
    };

    inGain = get (id::in_gain);
    eqOn = get (id::eq_on);       cut = get (id::eq_cut);
    lsF = get (id::eq_ls_f);      lsG = get (id::eq_ls_g);
    lmF = get (id::eq_lm_f);      lmG = get (id::eq_lm_g);      lmQ = get (id::eq_lm_q);
    hmF = get (id::eq_hm_f);      hmG = get (id::eq_hm_g);      hmQ = get (id::eq_hm_q);
    hsF = get (id::eq_hs_f);      hsG = get (id::eq_hs_g);
    glueOn = get (id::glue_on);   glueThr = get (id::glue_thr); glueRatio = get (id::glue_ratio);
    glueAtt = get (id::glue_att); glueRel = get (id::glue_rel); glueAuto = get (id::glue_auto);
    glueSc = get (id::glue_sc);   glueGain = get (id::glue_gain); glueMix = get (id::glue_mix);
    mbOn = get (id::mb_on);       imgOn = get (id::img_on);
    xoLow = get (id::xo_low);     xoHigh = get (id::xo_high);
    satOn = get (id::sat_on);     satMode = get (id::sat_mode); satDrive = get (id::sat_drive);
    satMix = get (id::sat_mix);   satTrim = get (id::sat_trim);
    limOn = get (id::lim_on);     limGain = get (id::lim_gain); limCeil = get (id::lim_ceil);
    limRel = get (id::lim_rel);   limAuto = get (id::lim_auto); limTp = get (id::lim_tp);
    dither = get (id::dither);    match = get (id::match);      bypass = get (id::bypass);

    for (size_t i = 0; i < 3; ++i)
    {
        thr[i] = get (id::mb_thr[i]);   ratio[i] = get (id::mb_ratio[i]);
        att[i] = get (id::mb_att[i]);   rel[i] = get (id::mb_rel[i]);
        gain[i] = get (id::mb_gain[i]); width[i] = get (id::width[i]);
    }
}

dsp::EngineParams ParameterReader::read() const
{
    const auto v = [] (Value p) { return p->load (std::memory_order_relaxed); };
    const auto on = [&] (Value p) { return v (p) > 0.5f; };

    dsp::EngineParams p;
    p.inputDb = v (inGain);
    p.eq = { on (eqOn), v (cut), v (lsF), v (lsG), v (lmF), v (lmG), v (lmQ),
             v (hmF), v (hmG), v (hmQ), v (hsF), v (hsG) };

    p.glue.on = on (glueOn);
    p.glue.comp = { v (glueThr), v (glueRatio), v (glueAtt), v (glueRel), on (glueAuto) };
    p.glue.sidechainHz = v (glueSc);
    p.glue.makeupDb = v (glueGain);
    p.glue.mix = v (glueMix) * 0.01f;

    p.multiband.dynamicsOn = on (mbOn);
    p.multiband.imageOn = on (imgOn);
    p.multiband.lowCrossHz = v (xoLow);
    p.multiband.highCrossHz = v (xoHigh);
    for (size_t i = 0; i < 3; ++i)
        p.multiband.bands[i] = { { v (thr[i]), v (ratio[i]), v (att[i]), v (rel[i]), false }, v (gain[i]), v (width[i]) * 0.01f };

    p.saturator = { on (satOn), (int) v (satMode), v (satDrive), v (satMix) * 0.01f, v (satTrim) };
    p.limiter = { on (limOn), v (limGain), v (limCeil), v (limRel), on (limAuto), on (limTp) };

    const int bits[] = { 0, 16, 24 };
    p.ditherBits = bits[juce::jlimit (0, 2, (int) v (dither))];
    p.gainMatch = on (match);
    p.bypass = on (bypass);
    return p;
}
} // namespace kwad
