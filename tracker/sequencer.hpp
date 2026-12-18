// MAX Tracker plugin: the step sequencer. It turns a song position (in steps, from the host's beat position or the
// plugin's own clock) into sample-accurate note / CC events, with the web app's step semantics:
//   * a step is a 16th note; a note sounds for 90% of its step (HOLD tracks: until the next note or OFF),
//   * VOL is the note's level (MIDI velocity = VOL, 96 when empty; the engines get VOL / 255 like the app),
//   * PR (probability lane), and the FX commands PR, SD (micro shift), RT (retrigger) and GL (slide) act,
//   * chords play every note of their voicing, RD-9 drum lanes play each voice,
//   * CC1 / CC2 lanes send their controller, automation lanes and the FL / RS commands move a sound parameter,
//   * OFF ends the track's notes.
// No allocation on the audio thread once reserve() has run.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <random>
#include <vector>

#include "song.hpp"

namespace mt {

struct SeqEvent {
    enum Type : uint8_t { NoteOn, NoteOff, Controller, Param } type = NoteOn;
    // Param: `note` = the automation lane (0..7) or kParamCutoff / kParamReso (the FL / RS commands), `velocity` = 0..127
    static constexpr int kParamCutoff = 100, kParamReso = 101;
    int track = 0;
    int slot = -1;        // bank slot 0..47 the note plays, -1 = the track's own sound
    int note = 60;        // or the CC number
    int velocity = 100;   // MIDI velocity 1..127, or the CC value
    float level = 0.25f;  // the level the app gives its engines (VOL / 255)
    int offset = 0;       // sample offset inside the block
    float norm = -1.f;    // Param from a curve: the value at full resolution 0..1 (-1 = velocity / 127)
    bool curve = false;   // Param from an automation curve (sent only when it changes)
};

class Sequencer {
public:
    Sequencer();
    void reserve();
    void setSeed(uint32_t seed) { rng_.seed(seed); }

    /// Where absolute step `abs` lands: the pattern and the step inside it (song or pattern mode).
    static void locate(const Song& s, long long abs, int& pattern, int& step, int& orderIndex);
    /// Steps in one pass of the song (song mode) or of the current pattern.
    static long long loopLength(const Song& s);

    /// One audio block. `pos` = song position in steps at the first sample (fractional), `stepsPerSample` from the
    /// tempo. Appends this block's events to `out` sorted by offset (note-offs first on a tie).
    void process(const Song& s, bool playing, double pos, double stepsPerSample, int numSamples, std::vector<SeqEvent>& out);
    /// Note-offs for everything sounding (transport stopped, position jumped, song replaced).
    void allNotesOff(std::vector<SeqEvent>& out, int offset = 0);
    bool anySounding() const { return !active_.empty(); }

    // where playback is, for the editor (any thread)
    std::atomic<int> playPattern{-1}, playStep{-1}, playOrder{-1};

private:
    struct Pending {
        double at;            // absolute step time
        SeqEvent ev;
        uint32_t order = 0;   // queue order (ties keep it)
    };
    struct Active { int track, slot, note; double offAt; bool hold; };

    void fireStep(const Song& s, long long abs);
    void curves(const Song& s, double pos, double end);
    void queue(double at, const SeqEvent& e) { pending_.push_back({at, e, queued_++}); }
    void noteOn(int track, int slot, int note, int vel, float level, double at, double len, bool hold);
    void releaseTrack(int track, double at);

    std::vector<Pending> pending_;
    std::vector<Active> active_;
    std::vector<Pending> sortBuf_;
    double expected_ = -1;     // where the next block should start if playback is continuous
    long long lastFired_ = -1; // the last absolute step that fired
    bool wasPlaying_ = false;
    uint32_t queued_ = 0;
    std::mt19937 rng_;
    std::array<std::array<float, kAutoLanes>, kMaxTracks> curveLast_{};
public:
    static constexpr int kCurveRes = 32;  // curve points per step (a 128th-note triplet... finer than any CC needs)
};

}  // namespace mt
