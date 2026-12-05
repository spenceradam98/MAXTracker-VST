// Generated list: one namespace per engine bank (each .inc defines the same names).
#include "presets.hpp"

namespace mt {
namespace {
namespace p_maxsynth {
#include "maxsynth.inc"
}
namespace p_jp8000 {
#include "jp8000.inc"
}
namespace p_vocoder {
#include "vocoder.inc"
}
namespace p_subbass {
#include "subbass.inc"
}
namespace p_retro {
#include "retro.inc"
}
namespace p_ps2 {
#include "ps2.inc"
}
namespace p_dx7 {
#include "dx7.inc"
}
namespace p_prophecy {
#include "prophecy.inc"
}
namespace p_rd9 {
#include "rd9.inc"
}
namespace p_proteus {
#include "proteus.inc"
}
namespace p_monologue {
#include "monologue.inc"
}
namespace p_td3 {
#include "td3.inc"
}
namespace p_microkorg {
#include "microkorg.inc"
}
namespace p_juno106 {
#include "juno106.inc"
}
namespace p_tr8 {
#include "tr8.inc"
}
namespace p_pd {
#include "pd.inc"
}
namespace p_wavetable {
#include "wavetable.inc"
}
namespace p_strings {
#include "strings.inc"
}
namespace p_vocal {
#include "vocal.inc"
}
namespace p_resonx {
#include "resonx.inc"
}
namespace p_specdrive {
#include "specdrive.inc"
}
namespace p_fizmo {
#include "fizmo.inc"
}
namespace p_weaver {
#include "weaver.inc"
}
namespace p_fbecho {
#include "fbecho.inc"
}
namespace p_modal {
#include "modal.inc"
}
namespace p_stoch {
#include "stoch.inc"
}
namespace p_ringshift {
#include "ringshift.inc"
}
namespace p_swarm {
#include "swarm.inc"
}
namespace p_quantum {
#include "quantum.inc"
}
namespace p_vowel {
#include "vowel.inc"
}
namespace p_marble {
#include "marble.inc"
}
namespace p_fractal {
#include "fractal.inc"
}
namespace p_etheric {
#include "etheric.inc"
}
namespace p_neural {
#include "neural.inc"
}
namespace p_mc303 {
#include "mc303.inc"
}
namespace p_tr808 {
#include "tr808.inc"
}
}  // namespace

const std::vector<PresetBank>& presetBanks() {
    static const std::vector<PresetBank> b = {
        {"maxsynth", p_maxsynth::kPresetCount, p_maxsynth::kPresetParams, p_maxsynth::kPresetNames, p_maxsynth::kPresetGroups, p_maxsynth::kPresetValues},
        {"jp8000", p_jp8000::kPresetCount, p_jp8000::kPresetParams, p_jp8000::kPresetNames, p_jp8000::kPresetGroups, p_jp8000::kPresetValues},
        {"vocoder", p_vocoder::kPresetCount, p_vocoder::kPresetParams, p_vocoder::kPresetNames, p_vocoder::kPresetGroups, p_vocoder::kPresetValues},
        {"subbass", p_subbass::kPresetCount, p_subbass::kPresetParams, p_subbass::kPresetNames, p_subbass::kPresetGroups, p_subbass::kPresetValues},
        {"retro", p_retro::kPresetCount, p_retro::kPresetParams, p_retro::kPresetNames, p_retro::kPresetGroups, p_retro::kPresetValues},
        {"ps2", p_ps2::kPresetCount, p_ps2::kPresetParams, p_ps2::kPresetNames, p_ps2::kPresetGroups, p_ps2::kPresetValues},
        {"dx7", p_dx7::kPresetCount, p_dx7::kPresetParams, p_dx7::kPresetNames, p_dx7::kPresetGroups, p_dx7::kPresetValues},
        {"prophecy", p_prophecy::kPresetCount, p_prophecy::kPresetParams, p_prophecy::kPresetNames, p_prophecy::kPresetGroups, p_prophecy::kPresetValues},
        {"rd9", p_rd9::kPresetCount, p_rd9::kPresetParams, p_rd9::kPresetNames, p_rd9::kPresetGroups, p_rd9::kPresetValues},
        {"proteus", p_proteus::kPresetCount, p_proteus::kPresetParams, p_proteus::kPresetNames, p_proteus::kPresetGroups, p_proteus::kPresetValues},
        {"monologue", p_monologue::kPresetCount, p_monologue::kPresetParams, p_monologue::kPresetNames, p_monologue::kPresetGroups, p_monologue::kPresetValues},
        {"td3", p_td3::kPresetCount, p_td3::kPresetParams, p_td3::kPresetNames, p_td3::kPresetGroups, p_td3::kPresetValues},
        {"microkorg", p_microkorg::kPresetCount, p_microkorg::kPresetParams, p_microkorg::kPresetNames, p_microkorg::kPresetGroups, p_microkorg::kPresetValues},
        {"juno106", p_juno106::kPresetCount, p_juno106::kPresetParams, p_juno106::kPresetNames, p_juno106::kPresetGroups, p_juno106::kPresetValues},
        {"tr8", p_tr8::kPresetCount, p_tr8::kPresetParams, p_tr8::kPresetNames, p_tr8::kPresetGroups, p_tr8::kPresetValues},
        {"pd", p_pd::kPresetCount, p_pd::kPresetParams, p_pd::kPresetNames, p_pd::kPresetGroups, p_pd::kPresetValues},
        {"wavetable", p_wavetable::kPresetCount, p_wavetable::kPresetParams, p_wavetable::kPresetNames, p_wavetable::kPresetGroups, p_wavetable::kPresetValues},
        {"strings", p_strings::kPresetCount, p_strings::kPresetParams, p_strings::kPresetNames, p_strings::kPresetGroups, p_strings::kPresetValues},
        {"vocal", p_vocal::kPresetCount, p_vocal::kPresetParams, p_vocal::kPresetNames, p_vocal::kPresetGroups, p_vocal::kPresetValues},
        {"resonx", p_resonx::kPresetCount, p_resonx::kPresetParams, p_resonx::kPresetNames, p_resonx::kPresetGroups, p_resonx::kPresetValues},
        {"specdrive", p_specdrive::kPresetCount, p_specdrive::kPresetParams, p_specdrive::kPresetNames, p_specdrive::kPresetGroups, p_specdrive::kPresetValues},
        {"fizmo", p_fizmo::kPresetCount, p_fizmo::kPresetParams, p_fizmo::kPresetNames, p_fizmo::kPresetGroups, p_fizmo::kPresetValues},
        {"weaver", p_weaver::kPresetCount, p_weaver::kPresetParams, p_weaver::kPresetNames, p_weaver::kPresetGroups, p_weaver::kPresetValues},
        {"fbecho", p_fbecho::kPresetCount, p_fbecho::kPresetParams, p_fbecho::kPresetNames, p_fbecho::kPresetGroups, p_fbecho::kPresetValues},
        {"modal", p_modal::kPresetCount, p_modal::kPresetParams, p_modal::kPresetNames, p_modal::kPresetGroups, p_modal::kPresetValues},
        {"stoch", p_stoch::kPresetCount, p_stoch::kPresetParams, p_stoch::kPresetNames, p_stoch::kPresetGroups, p_stoch::kPresetValues},
        {"ringshift", p_ringshift::kPresetCount, p_ringshift::kPresetParams, p_ringshift::kPresetNames, p_ringshift::kPresetGroups, p_ringshift::kPresetValues},
        {"swarm", p_swarm::kPresetCount, p_swarm::kPresetParams, p_swarm::kPresetNames, p_swarm::kPresetGroups, p_swarm::kPresetValues},
        {"quantum", p_quantum::kPresetCount, p_quantum::kPresetParams, p_quantum::kPresetNames, p_quantum::kPresetGroups, p_quantum::kPresetValues},
        {"vowel", p_vowel::kPresetCount, p_vowel::kPresetParams, p_vowel::kPresetNames, p_vowel::kPresetGroups, p_vowel::kPresetValues},
        {"marble", p_marble::kPresetCount, p_marble::kPresetParams, p_marble::kPresetNames, p_marble::kPresetGroups, p_marble::kPresetValues},
        {"fractal", p_fractal::kPresetCount, p_fractal::kPresetParams, p_fractal::kPresetNames, p_fractal::kPresetGroups, p_fractal::kPresetValues},
        {"etheric", p_etheric::kPresetCount, p_etheric::kPresetParams, p_etheric::kPresetNames, p_etheric::kPresetGroups, p_etheric::kPresetValues},
        {"neural", p_neural::kPresetCount, p_neural::kPresetParams, p_neural::kPresetNames, p_neural::kPresetGroups, p_neural::kPresetValues},
        {"mc303", p_mc303::kPresetCount, p_mc303::kPresetParams, p_mc303::kPresetNames, p_mc303::kPresetGroups, p_mc303::kPresetValues},
        {"tr808", p_tr808::kPresetCount, p_tr808::kPresetParams, p_tr808::kPresetNames, p_tr808::kPresetGroups, p_tr808::kPresetValues},
    };
    return b;
}

const PresetBank* presetBank(const std::string& kind) {
    for (const auto& b : presetBanks())
        if (kind == b.kind) return &b;
    return nullptr;
}

}  // namespace mt
