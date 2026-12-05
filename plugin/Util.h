// Small shared helpers for the editor.
#pragma once
#include <juce_core/juce_core.h>

#include "maxdesk/synth.hpp"
#include "presets.hpp"
#include "song.hpp"

namespace util {

inline juce::String utf8(const std::string& s) { return juce::String(juce::CharPointer_UTF8(s.c_str())); }

struct EngineChoice { std::string kind; juce::String label; };

/// Everything a sound can be, in menu order: the 36 MAX engines, the app's plain voices, a sample.
inline const std::vector<EngineChoice>& engineChoices() {
    static const std::vector<EngineChoice> list = [] {
        std::vector<EngineChoice> v;
        for (const auto& b : mt::presetBanks()) {
            const auto* sp = maxdesk::synth::engine(b.kind);
            v.push_back({b.kind, sp ? utf8(sp->label).toUpperCase() : utf8(b.kind).toUpperCase()});
        }
        for (const char* k : {"square", "sawtooth", "triangle", "sine", "fm", "noise", "kick"})
            v.push_back({k, "BASIC " + juce::String(k).toUpperCase()});
        v.push_back({"sample", "SAMPLE"});
        return v;
    }();
    return list;
}

inline juce::String engineLabel(const std::string& kind) {
    for (const auto& c : engineChoices())
        if (c.kind == kind) return c.label;
    return utf8(kind).toUpperCase();
}

inline juce::String soundLabel(const mt::Sound& s) {
    if (!s.valid()) return "EMPTY";
    if (s.isSample()) return s.name.empty() ? juce::String("SAMPLE") : utf8(s.name).toUpperCase();
    juce::String l = engineLabel(s.engine);
    if (s.preset < 0 && !s.name.empty() && utf8(s.name).toUpperCase() != l) return l + " · " + utf8(s.name).toUpperCase();
    if (s.preset >= 0)
        if (const auto* b = mt::presetBank(s.engine); b && s.preset < b->count) l << " · " << utf8(b->names[s.preset]);
    return l;
}

/// Sets a sound to preset `i` of its engine's bank.
inline void applyPreset(mt::Sound& s, int i) {
    const auto* b = mt::presetBank(s.engine);
    const auto* spec = maxdesk::synth::engine(s.engine);
    if (!b || !spec || i < 0 || i >= b->count) return;
    auto patch = maxdesk::synth::defaults(*spec);
    for (int k = 0; k < b->params && k < int(patch.size()); ++k) patch[size_t(k)] = b->values[size_t(i) * size_t(b->params) + size_t(k)];
    s.patch = maxdesk::synth::patchToJson(*spec, patch);
    s.preset = i;
    s.name = b->names[i];
}

/// Turns a sound into a fresh one of engine `kind` (its first preset).
inline void setEngine(mt::Sound& s, const std::string& kind) {
    const std::string keepName = s.name;
    s = mt::Sound{};
    s.engine = kind;
    if (kind == "sample") { s.name = keepName; return; }
    if (mt::presetBank(kind)) applyPreset(s, 0);
    else s.patch = {{"modRatio", 2}, {"modIndex", 100}};
    if (s.name.empty()) s.name = engineLabel(kind).toStdString();
}

}  // namespace util
