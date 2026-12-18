// MAX Tracker plugin: what leaves as MIDI when a parameter moves (shared by the plugin's MIDI output and the MIDI file
// export), and the MIDI file writer itself (drag a pattern or the song into Reaper as a .mid).
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "song.hpp"

namespace mt {

struct MidiBytes {
    uint8_t b[3] = {0, 0, 0};
    uint8_t len = 0;
};

/// The MIDI that moves parameter `id` of track t's sound (bank slot `slot`, -1 = its own) to `norm` (0..1):
/// an engine parameter's reserved CC, or an external parameter's message(s). Returns how many (0..4).
int paramMidi(const Song& s, int t, int slot, const std::string& id, double norm, MidiBytes out[4]);
/// What a track sends when playback starts: an external target's bank select and program change. Returns 0..2.
int startMidi(const Track& tr, MidiBytes out[2]);
/// Does track t send its automation as MIDI in every MODE (an external instrument)?
inline bool isExternal(const Song& s, int t) { return t >= 0 && t < s.trackCount() && s.tracks[size_t(t)].ext.enabled; }

/// Curves move in small steps; this passes a curve's message only when what it sends changed (per track and
/// controller / pitch bend / pressure / program), so a 7-bit CC isn't repeated 30 times a step.
struct CurveDedupe {
    std::array<std::array<int, 132>, kMaxTracks> last{};
    CurveDedupe() { reset(); }
    void reset() { for (auto& a : last) a.fill(-1); }
    bool pass(int track, const MidiBytes* m, int n);
};

struct MidiExportOptions {
    bool song = false;        // the whole song order (else one pattern)
    int pattern = 0;          // the pattern (when !song)
    int loops = 1;            // how many times through
    int ppq = 960;            // ticks per quarter note
    bool params = true;       // automation lanes / curves as CC (where they have a MIDI message)
    bool onlyTrack = false;   // just track `track`
    int track = 0;
};
/// A Standard MIDI File (type 1: a tempo track, then one track per tracker track with its name, on its MIDI channel).
std::vector<uint8_t> exportMidi(const Song& s, const MidiExportOptions& o);

}  // namespace mt
