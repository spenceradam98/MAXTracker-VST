// MAX Tracker plugin: every instrument the song needs, per track (the track's own sound plus each bank slot its steps
// name). Built on the message thread, swapped in under the processor's lock; instruments whose engine / sample did
// not change move over from the old rack so their notes and state carry on.
#pragma once
#include <array>
#include <memory>
#include <vector>

#include "instruments.hpp"
#include "song.hpp"

namespace mt {

class Rack {
public:
    struct Strip {
        std::unique_ptr<Instrument> own;
        std::array<std::unique_ptr<Instrument>, kBankSlots> slots;
        std::array<bool, kBankSlots + 1> adopt{};  // [slot+1]: take this one from the old rack at swap time
        std::vector<float> l, r;                   // the track's mix buffer
    };

    /// Which bank slots each track can play (its steps' INS values and its default instrument).
    static std::array<std::array<bool, kBankSlots>, kMaxTracks> slotsInUse(const Song& s);
    /// Builds what `s` needs. Instruments `old` already has with the same identity are marked for adopt().
    static std::unique_ptr<Rack> build(const Song& s, double sampleRate, int maxBlock, const Rack* old);
    /// Moves the marked instruments over from `old` (cheap: call under the lock), then pushes every sound's patch.
    void adopt(Rack& old, const Song& s);
    /// True when `s` needs an instrument this rack lacks or plays a different engine / sample than it has.
    bool needsRebuild(const Song& s) const;
    /// Pushes patches (same engine) after a sound edit. Any thread.
    void updateSounds(const Song& s);

    Instrument* get(int track, int slot) {
        if (track < 0 || track >= kMaxTracks) return nullptr;
        auto& st = strips[size_t(track)];
        return slot < 0 ? st.own.get() : slot < kBankSlots ? st.slots[size_t(slot)].get() : nullptr;
    }
    std::array<Strip, kMaxTracks> strips;
    double sampleRate = 48000;
    int maxBlock = 512;
};

}  // namespace mt
