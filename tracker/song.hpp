// MAX Tracker plugin: the song model (patterns, song order, tracks, the 48-slot Instrument Bank).
//
// It mirrors the MAX Tracker web app's project (lib/projectFile.js, format "maxtracker-project" v2) closely enough that
// a project saved by the app opens here and plays the same notes, and a project saved here opens in the app.
// No JUCE in here: the model, the JSON reader / writer and the sequencer build and test without the plugin.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "curves.hpp"
#include "nlohmann/json.hpp"

namespace mt {

constexpr int kMaxTracks = 16;
constexpr int kBankSlots = 48;
constexpr int kMaxSteps = 256;
constexpr int kMaxPatterns = 128;
constexpr int kDrumVoices = 11;
constexpr int kAutoLanes = 8;     // automation lanes per track (each drives one parameter of the track's sound)
constexpr int kAppMacroLanes = 32;  // the web app's macro1..macro32 lanes

enum : int16_t { kNoteEmpty = -1, kNoteOff = -2 };

/// The RD-9 drum lanes (one velocity per voice on a step), in the app's order: BD SD LT MT HT RS CP CH OH CR RD.
struct DrumVoice { const char* lane; const char* label; int note; };
extern const DrumVoice kDrumVoiceTable[kDrumVoices];

struct Step {
    int16_t note = kNoteEmpty;  // 0..127, kNoteEmpty, kNoteOff
    int16_t inst = -1;          // Instrument Bank slot 1..48, -1 = none (the track's own sound)
    int16_t vol = -1;           // 0..127, -1 = none
    int16_t pr = -1;            // probability 0..100 %, -1 = always
    int16_t cc1 = -1, ccv1 = -1, cc2 = -1, ccv2 = -1;
    char fx1[3] = {0, 0, 0}, fx2[3] = {0, 0, 0};  // 2-letter command, "" = none
    int16_t fv1 = -1, fv2 = -1;
    std::array<int8_t, 8> chord{};  // voicing as semitones above `note`; chordN = how many (0 = single note)
    int8_t chordN = 0;
    std::string chordSym;           // the app's label ("Cm7"), kept for the round trip
    std::array<uint8_t, kDrumVoices> drums{};  // 0 = no hit, else velocity 1..127
    std::array<int16_t, kAutoLanes> au{-1, -1, -1, -1, -1, -1, -1, -1};  // automation lane values 0..127, -1 = none

    bool empty() const;
    bool hasDrums() const;
    /// The FX value of command `code` on this step, or -1 when the step has none.
    int fx(const char* code) const;
};

using LaneCurves = std::array<Envelope, kAutoLanes>;

struct Pattern {
    std::string name;
    int length = 16;
    std::vector<std::vector<Step>> tracks;  // [track][step]
    /// Automation curves: [track][lane]. A lane with a curve plays the curve (continuously) instead of its step values.
    std::vector<LaneCurves> curves;
    void resize(int trackCount, int len);
    const Envelope* curve(int t, int lane) const {
        if (t < 0 || t >= int(curves.size()) || lane < 0 || lane >= kAutoLanes) return nullptr;
        const auto& e = curves[size_t(t)][size_t(lane)];
        return e.empty() ? nullptr : &e;
    }
    Step& at(int t, int s) { return tracks[size_t(t)][size_t(s)]; }
    const Step* get(int t, int s) const {
        if (t < 0 || t >= int(tracks.size()) || s < 0 || s >= int(tracks[size_t(t)].size())) return nullptr;
        return &tracks[size_t(t)][size_t(s)];
    }
};

/// A decoded sample (mono or stereo float).
struct SampleData {
    double rate = 44100;
    std::vector<std::vector<float>> ch;
    size_t frames() const { return ch.empty() ? 0 : ch[0].size(); }
};

/// What makes a sound: one of the 36 MAX engines, one of the app's plain voices
/// (square / sawtooth / triangle / sine / fm / noise / kick), or a sample.
struct Sound {
    std::string engine;            // "" = nothing
    std::string name;
    nlohmann::ordered_json patch;  // the engine's patch in the app's shape ({paramId: value}); the plain voices keep
                                   // {modRatio, modIndex}
    int preset = -1;               // the plugin's preset list index the patch came from (-1 = custom / imported)
    // sample sounds
    std::shared_ptr<const SampleData> sample;
    std::string b64;               // the WAV as the app embeds it (kept so the project round-trips)
    double rootFreq = 261.6255653005986, start = 0, end = 0;  // seconds; end 0 = whole sample
    std::vector<std::pair<double, double>> keys;  // Slice → Key Map: per-key (start, end) in seconds
    nlohmann::ordered_json extra;  // every other field of the app's slot, untouched

    bool isSynthEngine() const;    // one of the 36 MAX engines
    bool isBasic() const;          // square / sawtooth / triangle / sine / fm / noise / kick
    bool isSample() const { return engine == "sample" || (bool)sample; }
    bool valid() const { return !engine.empty() || (bool)sample; }
};

/// One parameter of an external instrument (the plugin after MAX Tracker in the FX chain, a hardware synth...), and
/// the MIDI message that moves it.
struct ExtParam {
    enum Kind : uint8_t { CC = 0, CC14, PitchBend, Aftertouch, Program, NRPN, KindCount };
    std::string name;   // "Cutoff"
    Kind kind = CC;
    int number = 74;    // CC (0..119, CC14: the MSB controller 0..31) or NRPN number (0..16383)
    int fxParam = -1;   // the target plug-in's parameter index, when a Reaper script linked it (-1 = unknown)
};
const char* extKindName(ExtParam::Kind k);   // "CC", "CC14", "PB", "AT", "PC", "NRPN"
ExtParam::Kind extKindFromName(const std::string& s);
/// The CCs handed out to a target's parameters, in order: free controllers that no synth treats specially
/// (mod wheel, volume, pan, sustain, data entry, bank select, RPN / NRPN and the channel-mode messages are skipped).
const std::vector<int>& extFreeCcs();

/// A track that plays an external instrument: its notes and automation leave as MIDI on the track's channel
/// in every MODE (SYNTHS too), and the track's MAX sound is silent.
struct ExtTarget {
    bool enabled = false;
    std::string fxName;      // what it drives, as Reaper names it ("VST3i: Serum 2 (Xfer Records)")
    std::string preset;      // the preset / Control Hub patch the routing script loaded (shown, and kept for re-routing)
    int program = -1;        // program change sent when playback starts (0..127, -1 = none)
    int bankMsb = -1;        // bank select (CC 0) sent before it (-1 = none)
    std::vector<ExtParam> params;  // up to kMaxExtParams
};
constexpr int kMaxExtParams = 128;
/// The automation-lane parameter id of external parameter i ("ext:3"), and back (-1 when `id` is not one).
std::string extParamId(int i);
int extParamIndex(const std::string& id);

struct Track {
    std::string name;
    uint32_t colour = 0xff4ad9d9;
    Sound own;                     // the track's own sound (plays when a step names no bank slot)
    float volume = 0.8f, pan = 0.f;  // pan -1..1
    bool mute = false, solo = false;
    int midiChannel = 1;           // 1..16: where the track's notes go in MIDI OUT mode
    int defaultInst = -1;          // bank slot new notes get, and that plays a step with no INS (-1 = own sound)
    bool hold = false;             // HOLD: a note sounds until the next note / OFF (else one step, as the app)
    bool ownOutput = false;        // instrument mode: the track plays on its own output pair instead of the main mix
    std::vector<std::string> autoParams;  // automation lanes: the parameter id each one drives on the track's sound
                                          // ("ext:N" = external parameter N when the track plays an external instrument)
    ExtTarget ext;                 // EXTERNAL: drive the plugin after MAX Tracker (or any MIDI instrument) instead
    nlohmann::ordered_json extra;  // the app's other track settings, untouched
};

struct Song {
    double bpm = 120;
    int stepsPerBeat = 4;          // a step is a 16th note, as in the app
    bool songMode = false;         // false = loop the current pattern, true = play the song order
    float masterVolume = 1.f;
    int currentPattern = 0;        // the pattern the editor shows and PATTERN mode loops
    std::vector<Pattern> patterns;
    std::vector<int> order;        // song order: pattern indices
    std::vector<Track> tracks;
    std::array<Sound, kBankSlots> bank;
    nlohmann::ordered_json extra;  // the app's other project fields, untouched

    static Song blank(int tracks = 8, int steps = 16);
    int trackCount() const { return int(tracks.size()); }
    /// The sound a step plays on track t (bank slot, else the track's default instrument, else its own sound).
    const Sound* soundFor(int t, const Step& s, int* slotOut = nullptr) const;
    /// The sound a track's lanes (and live MIDI) address: its default instrument's slot, else its own sound.
    const Sound& trackSound(int t) const;
    int trackSlot(int t) const;  // that slot 0..47, or -1 for the track's own sound
    /// Adds an automation lane for `paramId` on track t (or returns the lane already driving it); -1 when full.
    int addAutoLane(int t, const std::string& paramId);
    /// Removes lane k of track t; the lanes after it move up (in every pattern).
    void removeAutoLane(int t, int k);
    /// The name a lane shows: the knob's label, or the external parameter's name ("" = unbound).
    std::string laneLabel(int t, int k) const;
    void addTrack();
    void removeTrack(int t);
    int addPattern(int len, int afterIndex = -1);   // returns the new index
    /// A song laid out for one external instrument per track: `tracks` tracks on MIDI channels 1..n, each EXTERNAL.
    static Song externalLayout(int tracks, int steps = 16);
    int clonePattern(int index);
    void removePattern(int index);
    void clampOrder();
};

// ---- notes -------------------------------------------------------------------------------------------------------
std::string noteName(int midi);                 // 60 → "C-4", 61 → "C#4" (the app's spelling)
int parseNote(const std::string& s);            // "C-4" / "C#4" / "off" / "---" → midi / kNoteOff / kNoteEmpty

// ---- project files ------------------------------------------------------------------------------------------------
/// Reads a MAX Tracker project (the web app's .json, or the plugin's own state). Throws std::runtime_error.
Song songFromJson(const nlohmann::ordered_json& j, std::vector<std::string>* warnings = nullptr);
/// Writes the project in the app's format (opens in the web app).
nlohmann::ordered_json songToJson(const Song& s);

/// Curves and external targets as they sit in the project ("plugin" sections the web app leaves alone).
nlohmann::ordered_json envelopeToJson(const Envelope& e);  // [[x, y, tension?, hold?], ...]
Envelope envelopeFromJson(const nlohmann::ordered_json& a, float length);
nlohmann::ordered_json extToJson(const ExtTarget& x);
ExtTarget extFromJson(const nlohmann::ordered_json& j);

// ---- samples -------------------------------------------------------------------------------------------------------
std::vector<uint8_t> base64Decode(const std::string& s);
std::string base64Encode(const uint8_t* data, size_t n);
/// PCM 8/16/24/32-bit or float WAV → SampleData (nullptr when it can't be read).
std::shared_ptr<SampleData> decodeWav(const uint8_t* data, size_t n);
std::string encodeWav16(const SampleData& s);   // → base64 WAV

// ---- the web app's macro lanes -----------------------------------------------------------------------------------
/// The parameter the app's macro lane `lane` (0..31) drives on `engine` ("" = none / unknown engine).
const std::string& appMacroParam(const std::string& engine, int lane);
/// The app macro lane (0..31) that drives `param` on `engine`, or -1.
int appMacroLane(const std::string& engine, const std::string& param);

}  // namespace mt
