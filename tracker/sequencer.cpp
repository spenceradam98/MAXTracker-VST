#include "sequencer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace mt {

namespace {
constexpr double kInf = std::numeric_limits<double>::infinity();
// The app's RT mapping: 0..127 → 2..16 re-attacks per step (lib/fxCommands.js retrigCount).
int retrigCount(int v) { return std::max(2, std::min(16, int(std::lround(2 + (std::max(0, std::min(127, v)) / 127.0) * 14)))); }
}  // namespace

Sequencer::Sequencer() : rng_(0x4d415854u) {
    reserve();
    for (auto& t : curveLast_) t.fill(-1.f);
}

void Sequencer::reserve() {
    pending_.reserve(4096);
    active_.reserve(1024);
    sortBuf_.reserve(4096);
}

long long Sequencer::loopLength(const Song& s) {
    if (s.patterns.empty()) return 1;
    if (!s.songMode) {
        const int p = std::max(0, std::min(int(s.patterns.size()) - 1, s.currentPattern));
        return std::max(1, s.patterns[size_t(p)].length);
    }
    long long total = 0;
    for (int o : s.order)
        if (o >= 0 && o < int(s.patterns.size())) total += std::max(1, s.patterns[size_t(o)].length);
    return std::max<long long>(1, total);
}

void Sequencer::locate(const Song& s, long long abs, int& pattern, int& step, int& orderIndex) {
    pattern = step = 0;
    orderIndex = -1;
    if (s.patterns.empty()) return;
    const long long len = loopLength(s);
    long long a = abs % len;
    if (a < 0) a += len;
    if (!s.songMode) {
        pattern = std::max(0, std::min(int(s.patterns.size()) - 1, s.currentPattern));
        step = int(a);
        return;
    }
    for (int i = 0; i < int(s.order.size()); ++i) {
        const int o = s.order[size_t(i)];
        if (o < 0 || o >= int(s.patterns.size())) continue;
        const int pl = std::max(1, s.patterns[size_t(o)].length);
        if (a < pl) {
            pattern = o;
            step = int(a);
            orderIndex = i;
            return;
        }
        a -= pl;
    }
}

void Sequencer::noteOn(int track, int slot, int note, int vel, float level, double at, double len, bool hold) {
    // The same pitch still sounding on this track and instrument lets go first (a slide's long gate, a retrigger),
    // so its late note-off can't cut the new note.
    for (auto& a : active_)
        if (a.track == track && a.slot == slot && a.note == note && a.offAt > at) {
            if (a.offAt == kInf) {
                SeqEvent off;
                off.type = SeqEvent::NoteOff;
                off.track = track; off.slot = slot; off.note = note; off.velocity = 0;
                queue(at, off);
            } else {
                for (auto& p : pending_)
                    if (p.ev.type == SeqEvent::NoteOff && p.ev.track == track && p.ev.slot == slot && p.ev.note == note &&
                        std::abs(p.at - a.offAt) < 1e-9)
                        p.at = at;
            }
            a.offAt = at;
        }
    SeqEvent on;
    on.type = SeqEvent::NoteOn;
    on.track = track;
    on.slot = slot;
    on.note = note;
    on.velocity = std::max(1, std::min(127, vel));
    on.level = level;
    queue(at, on);
    const double offAt = hold ? kInf : at + len;
    active_.push_back({track, slot, note, offAt, hold});
    if (!hold) {
        SeqEvent off = on;
        off.type = SeqEvent::NoteOff;
        off.velocity = 0;
        queue(offAt, off);
    }
}

void Sequencer::releaseTrack(int track, double at) {
    for (auto& a : active_)
        if (a.track == track && a.offAt > at) {
            if (a.offAt == kInf) {
                SeqEvent off;
                off.type = SeqEvent::NoteOff;
                off.track = track; off.slot = a.slot; off.note = a.note; off.velocity = 0;
                queue(at, off);
            } else {
                for (auto& p : pending_)
                    if (p.ev.type == SeqEvent::NoteOff && p.ev.track == track && p.ev.slot == a.slot && p.ev.note == a.note &&
                        std::abs(p.at - a.offAt) < 1e-9)
                        p.at = at;
            }
            a.offAt = at;
        }
}

void Sequencer::fireStep(const Song& s, long long abs) {
    int p, st, oi;
    locate(s, abs, p, st, oi);
    playPattern.store(p);
    playStep.store(st);
    playOrder.store(oi);
    if (p < 0 || p >= int(s.patterns.size())) return;
    const Pattern& pat = s.patterns[size_t(p)];
    bool anySolo = false;
    for (const auto& t : s.tracks) anySolo = anySolo || t.solo;
    std::uniform_real_distribution<double> uni(0.0, 1.0);
    const double t0 = double(abs);

    for (int t = 0; t < s.trackCount(); ++t) {
        const Step* sp = pat.get(t, st);
        if (!sp) continue;
        const Step& x = *sp;
        const Track& tr = s.tracks[size_t(t)];
        // automation lanes and the FL / RS commands: queued before the step's notes so a note on the same step
        // starts with the new value
        auto param = [&](int which, int slot, int val) {
            SeqEvent e;
            e.type = SeqEvent::Param;
            e.track = t;
            e.slot = slot;
            e.note = which;
            e.velocity = std::max(0, std::min(127, val));
            queue(t0, e);
        };
        for (int k = 0; k < kAutoLanes && k < int(tr.autoParams.size()); ++k)
            if (x.au[size_t(k)] >= 0 && !tr.autoParams[size_t(k)].empty() && !pat.curve(t, k)) param(k, s.trackSlot(t), x.au[size_t(k)]);
        {
            const int ins = x.inst >= 1 ? x.inst : tr.defaultInst;
            const int slot = ins >= 1 && ins <= kBankSlots ? ins - 1 : -1;
            if (const int fl = x.fx("FL"); fl >= 0) param(SeqEvent::kParamCutoff, slot, fl);
            if (const int rs = x.fx("RS"); rs >= 0) param(SeqEvent::kParamReso, slot, rs);
        }
        if (x.note == kNoteOff) {
            releaseTrack(t, t0);
            continue;
        }
        if (tr.mute || (anySolo && !tr.solo)) continue;

        auto cc = [&](int num, int val) {
            SeqEvent e;
            e.type = SeqEvent::Controller;
            e.track = t;
            e.note = num;
            e.velocity = val;
            queue(t0, e);
        };
        if (x.cc1 >= 0 && x.ccv1 >= 0) cc(x.cc1, x.ccv1);
        if (x.cc2 >= 0 && x.ccv2 >= 0) cc(x.cc2, x.ccv2);

        const bool sounds = x.note >= 0 || x.hasDrums();
        if (!sounds) continue;
        // PR command, then the PR lane (both as the app)
        const int prFx = x.fx("PR");
        if (prFx >= 0 && uni(rng_) > prFx / 127.0) continue;
        if (x.pr >= 0 && uni(rng_) * 100.0 >= x.pr) continue;

        const int sd = x.fx("SD");
        const double at = t0 + (sd > 0 ? (sd / 127.0) * 0.9 : 0.0);
        const int rt = x.fx("RT");
        const int reps = rt >= 0 ? retrigCount(rt) : 1;
        const bool slide = x.fx("GL") >= 0;
        const int ins = x.inst >= 1 ? x.inst : tr.defaultInst;
        const int slot = ins >= 1 && ins <= kBankSlots ? ins - 1 : -1;

        // RD-9 drum lanes: every voice on the step is its own note
        if (x.hasDrums())
            for (int d = 0; d < kDrumVoices; ++d) {
                const int v = x.drums[size_t(d)];
                if (!v) continue;
                for (int r = 0; r < reps; ++r)
                    noteOn(t, slot, kDrumVoiceTable[d].note, v, float(v) / 255.f, at + double(r) / reps, 0.9 / reps, false);
            }

        if (x.note < 0) continue;
        const int vel = x.vol >= 0 ? std::max(1, int(x.vol)) : 96;
        const float level = float(x.vol >= 0 ? x.vol : 0x40) / 255.f;
        const bool hold = tr.hold && reps == 1;
        if (tr.hold) releaseTrack(t, at);
        int notes[8];
        int nn = 0;
        if (x.chordN >= 2)
            for (int i = 0; i < x.chordN && i < 8; ++i) notes[nn++] = std::max(0, std::min(127, x.note + x.chord[size_t(i)]));
        else
            notes[nn++] = x.note;
        for (int r = 0; r < reps; ++r) {
            const double len = reps > 1 ? 0.9 / reps : (slide ? 1.08 : 0.9);
            for (int i = 0; i < nn; ++i) noteOn(t, slot, notes[i], vel, level, at + double(r) / reps, len, hold);
        }
    }
}

// The automation curves of the pattern(s) under [pos, end): a Param event at each curve point grid line where the
// value moved (by more than about 1/2000 of the range).
void Sequencer::curves(const Song& s, double pos, double end) {
    bool any = false;
    for (const auto& p : s.patterns) {
        for (const auto& tc : p.curves)
            for (const auto& e : tc) any = any || !e.empty();
        if (any) break;
    }
    if (!any) return;
    const long long m0 = (long long)std::ceil(std::max(0.0, pos) * kCurveRes - 1e-6);
    for (long long m = m0; double(m) < end * kCurveRes - 1e-6; ++m) {
        const double g = double(m) / kCurveRes;
        const long long abs = (long long)std::floor(g + 1e-9);
        int p, st, oi;
        locate(s, abs, p, st, oi);
        if (p < 0 || p >= int(s.patterns.size())) continue;
        const Pattern& pat = s.patterns[size_t(p)];
        const double x = st + (g - double(abs));
        for (int t = 0; t < s.trackCount() && t < kMaxTracks; ++t) {
            const auto& ap = s.tracks[size_t(t)].autoParams;
            for (int k = 0; k < kAutoLanes && k < int(ap.size()); ++k) {
                if (ap[size_t(k)].empty()) continue;
                const Envelope* e = pat.curve(t, k);
                if (!e) continue;
                const float v = e->at(x);
                float& last = curveLast_[size_t(t)][size_t(k)];
                if (last >= 0 && std::abs(v - last) < 1.f / 2048.f) continue;
                last = v;
                SeqEvent ev;
                ev.type = SeqEvent::Param;
                ev.track = t;
                ev.slot = s.trackSlot(t);
                ev.note = k;
                ev.velocity = std::max(0, std::min(127, int(std::lround(v * 127.0))));
                ev.norm = v;
                ev.curve = true;
                queue(g, ev);
            }
        }
    }
}

void Sequencer::allNotesOff(std::vector<SeqEvent>& out, int offset) {
    for (size_t i = 0; i < active_.size(); ++i) {
        const auto& a = active_[i];
        bool dup = false;
        for (size_t k = 0; k < i && !dup; ++k)
            dup = active_[k].track == a.track && active_[k].slot == a.slot && active_[k].note == a.note;
        if (dup) continue;
        SeqEvent off;
        off.type = SeqEvent::NoteOff;
        off.track = a.track; off.slot = a.slot; off.note = a.note; off.velocity = 0; off.offset = offset;
        out.push_back(off);
    }
    active_.clear();
    pending_.clear();
}

void Sequencer::process(const Song& s, bool playing, double pos, double sps, int n, std::vector<SeqEvent>& out) {
    if (!playing || n <= 0 || !(sps > 0)) {
        if (wasPlaying_ || !active_.empty()) allNotesOff(out, 0);
        wasPlaying_ = false;
        expected_ = -1;
        playPattern.store(-1);
        playStep.store(-1);
        playOrder.store(-1);
        return;
    }
    const double end = pos + sps * n;
    // a jump: the host looped, the user moved the cursor, or playback just started
    const bool jump = !wasPlaying_ || expected_ < 0 || std::abs(pos - expected_) > std::max(0.05, sps * 8);
    if (jump) {
        if (!active_.empty() || !pending_.empty()) allNotesOff(out, 0);
        lastFired_ = (long long)std::ceil(pos - 1e-7) - 1;
        for (auto& t : curveLast_) t.fill(-1.f);
    }
    wasPlaying_ = true;
    expected_ = end;

    for (long long k = lastFired_ + 1; double(k) < end - 1e-9; ++k) {
        lastFired_ = k;
        if (k < 0) continue;
        fireStep(s, k);
    }
    curves(s, pos, end);

    // dispatch what falls inside this block
    sortBuf_.clear();
    for (size_t i = 0; i < pending_.size();) {
        if (pending_[i].at < end - 1e-9) {
            sortBuf_.push_back(pending_[i]);
            pending_[i] = pending_.back();
            pending_.pop_back();
        } else {
            ++i;
        }
    }
    std::stable_sort(sortBuf_.begin(), sortBuf_.end(), [](const Pending& a, const Pending& b) {
        const long long ia = (long long)std::floor(a.at * 1e6), ib = (long long)std::floor(b.at * 1e6);
        if (ia != ib) return ia < ib;
        const bool oa = a.ev.type == SeqEvent::NoteOff, ob = b.ev.type == SeqEvent::NoteOff;
        if (oa != ob) return oa;  // offs first on a tie
        return a.order < b.order;
    });
    for (auto& p : sortBuf_) {
        SeqEvent e = p.ev;
        e.offset = std::max(0, std::min(n - 1, int(std::floor((p.at - pos) / sps + 1e-6))));
        if (e.type == SeqEvent::NoteOff)
            for (size_t i = 0; i < active_.size(); ++i)
                if (active_[i].track == e.track && active_[i].slot == e.slot && active_[i].note == e.note &&
                    std::abs(active_[i].offAt - p.at) < 1e-6) {
                    active_[i] = active_.back();
                    active_.pop_back();
                    break;
                }
        out.push_back(e);
    }
}

}  // namespace mt
