#pragma once
#include "Parameters.h"

namespace kwad
{
struct FactoryPreset
{
    const char* name;
    std::vector<std::pair<const char*, float>> values;    // anything not listed goes to its default
};

/** Starting points. Threshold-based settings assume a mix peaking around -6 dBFS. */
inline const std::vector<FactoryPreset>& factoryPresets()
{
    using namespace id;
    static const std::vector<FactoryPreset> presets
    {
        { "Default", {} },

        { "Clean Streaming", {
            { eq_cut, 24 }, { eq_hs_g, 0.8f },
            { glue_on, 1 }, { glue_thr, -16 }, { glue_ratio, 1.5f }, { glue_att, 30 },
            { lim_gain, 3 }, { lim_ceil, -1 }, { target, -14 } } },

        { "Trap / Hip-Hop", {
            { eq_cut, 25 }, { eq_ls_f, 70 }, { eq_ls_g, 1 }, { eq_lm_f, 280 }, { eq_lm_g, -1.5f }, { eq_hs_g, 1.5f },
            { glue_on, 1 }, { glue_thr, -14 }, { glue_ratio, 2 }, { glue_att, 40 }, { glue_sc, 140 },
            { img_on, 1 }, { "img_l", 0 }, { "img_h", 115 }, { xo_low, 110 },
            { sat_on, 1 }, { sat_mode, 2 }, { sat_drive, 4 },
            { lim_gain, 6 }, { lim_rel, 80 }, { target, -9 } } },

        { "Club / EDM", {
            { eq_cut, 28 }, { eq_lm_f, 350 }, { eq_lm_g, -1 }, { eq_hs_g, 1.5f },
            { glue_on, 1 }, { glue_thr, -16 }, { glue_ratio, 2 }, { glue_att, 20 }, { glue_sc, 120 },
            { mb_on, 1 }, { "mb_l_thr", -18 }, { "mb_m_thr", -22 }, { "mb_h_thr", -28 }, { "mb_h_gain", 1 },
            { img_on, 1 }, { "img_l", 0 }, { "img_h", 125 },
            { sat_on, 1 }, { sat_mode, 2 }, { sat_drive, 5 },
            { lim_gain, 7 }, { lim_ceil, -0.5f }, { lim_rel, 60 }, { target, -8 } } },

        { "Soundsystem", {
            { eq_cut, 24 }, { eq_ls_f, 60 }, { eq_ls_g, 2 }, { eq_lm_f, 240 }, { eq_lm_g, -2 }, { eq_hm_f, 3500 }, { eq_hm_g, 0.8f },
            { glue_on, 1 }, { glue_thr, -15 }, { glue_ratio, 2 }, { glue_att, 50 }, { glue_sc, 160 },
            { mb_on, 1 }, { xo_low, 100 }, { "mb_l_thr", -16 }, { "mb_l_ratio", 3 }, { "mb_l_rel", 160 }, { "mb_m_thr", -18 }, { "mb_h_thr", -26 },
            { img_on, 1 }, { "img_l", 0 }, { "img_h", 110 },
            { sat_on, 1 }, { sat_mode, 0 }, { sat_drive, 3 },
            { lim_gain, 5 }, { lim_rel, 150 }, { target, -10 } } },

        { "Warm Tape", {
            { eq_cut, 30 }, { eq_ls_g, 1.2f }, { eq_hm_f, 3200 }, { eq_hm_g, -0.8f }, { eq_hs_f, 12000 }, { eq_hs_g, -1.5f },
            { glue_on, 1 }, { glue_thr, -20 }, { glue_ratio, 1.8f }, { glue_att, 15 }, { glue_mix, 70 },
            { sat_on, 1 }, { sat_mode, 0 }, { sat_drive, 7 },
            { lim_gain, 3 }, { target, -14 } } },

        { "Vocal Forward", {
            { eq_cut, 28 }, { eq_lm_f, 260 }, { eq_lm_g, -1.5f }, { eq_hm_f, 2800 }, { eq_hm_g, 1.5f }, { eq_hm_q, 0.6f }, { eq_hs_f, 12000 }, { eq_hs_g, 1.5f },
            { glue_on, 1 }, { glue_thr, -16 }, { glue_ratio, 1.8f },
            { sat_on, 1 }, { sat_mode, 1 }, { sat_drive, 2 }, { sat_mix, 60 },
            { lim_gain, 4 }, { target, -11 } } },

        { "Limiter Only", { { eq_on, 0 }, { lim_gain, 4 } } },
    };
    return presets;
}
} // namespace kwad
