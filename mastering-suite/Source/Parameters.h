#pragma once
#include "dsp/Engine.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace kwad
{
/** Parameter IDs. Saved projects and automation refer to these: never rename one. */
namespace id
{
    #define KWAD_ID(name) inline constexpr const char* name = #name;
    KWAD_ID (in_gain)
    KWAD_ID (eq_on)     KWAD_ID (eq_cut)
    KWAD_ID (eq_ls_f)   KWAD_ID (eq_ls_g)
    KWAD_ID (eq_lm_f)   KWAD_ID (eq_lm_g)   KWAD_ID (eq_lm_q)
    KWAD_ID (eq_hm_f)   KWAD_ID (eq_hm_g)   KWAD_ID (eq_hm_q)
    KWAD_ID (eq_hs_f)   KWAD_ID (eq_hs_g)
    KWAD_ID (glue_on)   KWAD_ID (glue_thr)  KWAD_ID (glue_ratio) KWAD_ID (glue_att) KWAD_ID (glue_rel)
    KWAD_ID (glue_auto) KWAD_ID (glue_sc)   KWAD_ID (glue_gain)  KWAD_ID (glue_mix)
    KWAD_ID (mb_on)     KWAD_ID (img_on)    KWAD_ID (xo_low)     KWAD_ID (xo_high)
    KWAD_ID (sat_on)    KWAD_ID (sat_mode)  KWAD_ID (sat_drive)  KWAD_ID (sat_mix)  KWAD_ID (sat_trim)
    KWAD_ID (lim_on)    KWAD_ID (lim_gain)  KWAD_ID (lim_ceil)   KWAD_ID (lim_rel)  KWAD_ID (lim_auto) KWAD_ID (lim_tp)
    KWAD_ID (dither)    KWAD_ID (target)    KWAD_ID (match)      KWAD_ID (bypass)
    #undef KWAD_ID

    inline constexpr const char* mb_thr[]   = { "mb_l_thr",   "mb_m_thr",   "mb_h_thr" };
    inline constexpr const char* mb_ratio[] = { "mb_l_ratio", "mb_m_ratio", "mb_h_ratio" };
    inline constexpr const char* mb_att[]   = { "mb_l_att",   "mb_m_att",   "mb_h_att" };
    inline constexpr const char* mb_rel[]   = { "mb_l_rel",   "mb_m_rel",   "mb_h_rel" };
    inline constexpr const char* mb_gain[]  = { "mb_l_gain",  "mb_m_gain",  "mb_h_gain" };
    inline constexpr const char* width[]    = { "img_l",      "img_m",      "img_h" };
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

/** Reads the parameters' current values into engine units. Real-time safe. */
class ParameterReader
{
public:
    explicit ParameterReader (juce::AudioProcessorValueTreeState&);
    dsp::EngineParams read() const;

private:
    using Value = std::atomic<float>*;
    Value inGain, eqOn, cut, lsF, lsG, lmF, lmG, lmQ, hmF, hmG, hmQ, hsF, hsG,
          glueOn, glueThr, glueRatio, glueAtt, glueRel, glueAuto, glueSc, glueGain, glueMix,
          mbOn, imgOn, xoLow, xoHigh, satOn, satMode, satDrive, satMix, satTrim,
          limOn, limGain, limCeil, limRel, limAuto, limTp, dither, match, bypass;
    std::array<Value, 3> thr, ratio, att, rel, gain, width;
};
} // namespace kwad
