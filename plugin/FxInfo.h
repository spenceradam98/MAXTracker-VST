// MAX Tracker plugin: the FX1 / FX2 command table (the web app's lib/fxCommands.js), so the FX lanes can say what a
// command does. `plays` marks the commands the plugin acts on; the others are kept in the pattern for the web app.
#pragma once
#include <juce_core/juce_core.h>

#include <vector>

namespace fxinfo {

struct Command { const char* code; const char* label; const char* hint; bool plays; };

inline const std::vector<Command>& commands() {
    static const std::vector<Command> c = {
        {"RT", "RETRIG", "re-attacks within the step (00 = 2x ... 7F = 16x)", true},
        {"PR", "PROB", "trigger probability (00 = never ... 7F = always)", true},
        {"SD", "SHIFT", "micro-timing: delays the note by up to 90% of a step", true},
        {"GL", "SLIDE", "303 slide: the note holds into the next one", true},
        {"FL", "FILTER", "sets the sound's filter cutoff (00 ... 7F)", true},
        {"RS", "RESO", "sets the sound's filter resonance (00 ... 7F)", true},
        {"OF", "OFFSET", "sample start offset", false},
        {"RV", "REVERSE", "backward playback", false},
        {"BT", "BITCRSH", "bit depth reduction", false},
        {"SR", "SRATE", "sample rate reduction", false},
        {"PN", "PAN", "pan automation", false},
        {"RB", "REVERB", "reverb send automation", false},
        {"DL", "DELAY", "delay send automation", false},
        {"VL", "VOLUME", "volume automation", false},
        {"RC", "RATCHET", "ratchet curve for an RT burst", false},
        {"TM", "TIMBRE", "pushes the main timbre of the step", false},
        {"PH", "PHONEME", "VOCAL: the syllable the step sings", false},
        {"MO", "MORPH", "WAVETABLE: the step's A to B morph", false},
        {"VX", "VECTOR X", "FIZMO-90: the step's vector X", false},
        {"VY", "VECTOR Y", "FIZMO-90: the step's vector Y", false},
        {"ST", "STUTTER", "STUTTER-GRID: repeats a slice of the last bar", false},
        {"SV", "STUT DIR", "STUTTER-GRID: slice direction", false},
        {"SP", "STUT PITCH", "STUTTER-GRID: pitch of the repeats", false},
        {"FZ", "FREEZE", "STUTTER-GRID: freezes the buffer", false},
    };
    return c;
}

inline const Command* find(const char* code) {
    if (!code || !code[0]) return nullptr;
    for (const auto& c : commands())
        if (c.code[0] == code[0] && c.code[1] == code[1]) return &c;
    return nullptr;
}

/// "SD SHIFT: micro-timing ..." (or "XX: not a MAX Tracker command").
inline juce::String describe(const char* code, int value = -1) {
    if (!code || !code[0]) return {};
    const auto* c = find(code);
    juce::String s = juce::String(code).substring(0, 2);
    if (!c) return s + ": not a MAX Tracker FX command";
    s << " " << c->label << ": " << c->hint;
    if (value >= 0) s << "  [value " << value << "]";
    if (!c->plays) s << "  (kept for the web app; the plugin doesn't play it)";
    return s;
}

}  // namespace fxinfo
