#include "midimap.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "maxdesk/synth.hpp"
#include "sequencer.hpp"

namespace mt {

namespace {
inline int clamp(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }
inline MidiBytes msg(int a, int b, int c, int len = 3) {
    MidiBytes m;
    m.b[0] = uint8_t(a);
    m.b[1] = uint8_t(clamp(b, 0, 127));
    m.b[2] = uint8_t(clamp(c, 0, 127));
    m.len = uint8_t(len);
    return m;
}
}  // namespace

int paramMidi(const Song& s, int t, int slot, const std::string& id, double norm, MidiBytes out[4]) {
    if (t < 0 || t >= s.trackCount() || id.empty()) return 0;
    const auto& tr = s.tracks[size_t(t)];
    const int ch = clamp(tr.midiChannel, 1, 16) - 1;
    norm = std::max(0.0, std::min(1.0, norm));
    const int v7 = int(std::lround(norm * 127.0));
    const int v14 = int(std::lround(norm * 16383.0));
    if (const int ei = extParamIndex(id); ei >= 0) {
        if (ei >= int(tr.ext.params.size())) return 0;
        const auto& p = tr.ext.params[size_t(ei)];
        switch (p.kind) {
            case ExtParam::CC: out[0] = msg(0xB0 | ch, clamp(p.number, 0, 119), v7); return 1;
            case ExtParam::CC14:
                out[0] = msg(0xB0 | ch, clamp(p.number, 0, 31), v14 >> 7);
                out[1] = msg(0xB0 | ch, clamp(p.number, 0, 31) + 32, v14 & 127);
                return 2;
            case ExtParam::PitchBend: out[0] = msg(0xE0 | ch, v14 & 127, v14 >> 7); return 1;
            case ExtParam::Aftertouch: out[0] = msg(0xD0 | ch, v7, 0, 2); return 1;
            case ExtParam::Program: out[0] = msg(0xC0 | ch, v7, 0, 2); return 1;
            case ExtParam::NRPN: {
                const int n = clamp(p.number, 0, 16383);
                out[0] = msg(0xB0 | ch, 99, n >> 7);
                out[1] = msg(0xB0 | ch, 98, n & 127);
                out[2] = msg(0xB0 | ch, 6, v14 >> 7);
                out[3] = msg(0xB0 | ch, 38, v14 & 127);
                return 4;
            }
            default: return 0;
        }
    }
    const auto& snd = slot >= 0 && slot < kBankSlots ? s.bank[size_t(slot)] : tr.own;
    if (const auto* spec = maxdesk::synth::engine(snd.engine)) {
        const int pi = spec->index(id);
        const int cc = pi >= 0 ? spec->params[size_t(pi)].cc : -1;
        if (cc >= 0 && cc < 128) { out[0] = msg(0xB0 | ch, cc, v7); return 1; }
    }
    return 0;
}

int startMidi(const Track& tr, MidiBytes out[2]) {
    if (!tr.ext.enabled || tr.ext.program < 0) return 0;
    const int ch = clamp(tr.midiChannel, 1, 16) - 1;
    int n = 0;
    if (tr.ext.bankMsb >= 0) out[n++] = msg(0xB0 | ch, 0, tr.ext.bankMsb);
    out[n++] = msg(0xC0 | ch, tr.ext.program, 0, 2);
    return n;
}

bool CurveDedupe::pass(int track, const MidiBytes* m, int n) {
    if (n <= 0 || track < 0 || track >= kMaxTracks) return true;
    const int hi = m[0].b[0] & 0xf0;
    // the key: the controller a CC / 14-bit CC / NRPN ends on, or pitch bend / pressure / program
    const int key = hi == 0xb0 ? (n == 4 ? 128 + 3 : m[0].b[1]) : hi == 0xe0 ? 128 : hi == 0xd0 ? 129 : 130;
    uint32_t h = 2166136261u;  // the whole message, hashed
    for (int i = 0; i < n; ++i)
        for (int k = 0; k < m[i].len; ++k) h = (h ^ m[i].b[k]) * 16777619u;
    const int val = int(h & 0x7fffffff);
    int& l = last[size_t(track)][size_t(key)];
    if (l == val) return false;
    l = val;
    return true;
}
// ---- the MIDI file -----------------------------------------------------------------------------------------------------
namespace {
struct TimedMsg { long long tick; MidiBytes m; int order; };

void putVar(std::vector<uint8_t>& o, uint32_t v) {
    uint8_t buf[5];
    int n = 0;
    buf[n++] = uint8_t(v & 0x7f);
    while ((v >>= 7) != 0) buf[n++] = uint8_t(0x80 | (v & 0x7f));
    while (n > 0) o.push_back(buf[--n]);
}
void put32(std::vector<uint8_t>& o, uint32_t v) { for (int i = 3; i >= 0; --i) o.push_back(uint8_t(v >> (i * 8))); }
void put16(std::vector<uint8_t>& o, uint16_t v) { o.push_back(uint8_t(v >> 8)); o.push_back(uint8_t(v)); }
void meta(std::vector<uint8_t>& o, uint8_t type, const std::string& data) {
    o.push_back(0xff);
    o.push_back(type);
    putVar(o, uint32_t(data.size()));
    o.insert(o.end(), data.begin(), data.end());
}
void chunk(std::vector<uint8_t>& file, const std::vector<uint8_t>& body) {
    file.insert(file.end(), {'M', 'T', 'r', 'k'});
    put32(file, uint32_t(body.size()));
    file.insert(file.end(), body.begin(), body.end());
}
}  // namespace

std::vector<uint8_t> exportMidi(const Song& in, const MidiExportOptions& o) {
    Song s = in;
    s.songMode = o.song;
    if (!o.song) s.currentPattern = std::max(0, std::min(int(s.patterns.size()) - 1, o.pattern));
    const int ppq = std::max(24, std::min(15360, o.ppq));
    const double ticksPerStep = double(ppq) / std::max(1, s.stepsPerBeat);
    const long long steps = Sequencer::loopLength(s) * std::max(1, o.loops);
    const long long totalTicks = (long long)std::llround(double(steps) * ticksPerStep);

    std::vector<std::vector<TimedMsg>> per(size_t(s.trackCount()));
    int order = 0;
    // external targets' program changes at the start
    for (int t = 0; t < s.trackCount(); ++t) {
        MidiBytes m[2];
        const int n = startMidi(s.tracks[size_t(t)], m);
        for (int i = 0; i < n; ++i) per[size_t(t)].push_back({0, m[i], order++});
    }
    // run the sequencer with one "sample" per tick
    Sequencer seq;
    std::vector<SeqEvent> ev;
    CurveDedupe dedupe;
    const double sps = 1.0 / ticksPerStep;
    const int block = 480;
    for (long long tick = 0; tick < totalTicks; tick += block) {
        const int n = int(std::min<long long>(block, totalTicks - tick));
        ev.clear();
        seq.process(s, true, double(tick) * sps, sps, n, ev);
        for (const auto& e : ev) {
            if (e.track < 0 || e.track >= s.trackCount()) continue;
            const long long at = tick + e.offset;
            const int ch = std::max(1, std::min(16, s.tracks[size_t(e.track)].midiChannel)) - 1;
            auto& dst = per[size_t(e.track)];
            if (e.type == SeqEvent::NoteOn) dst.push_back({at, msg(0x90 | ch, e.note, std::max(1, e.velocity)), order++});
            else if (e.type == SeqEvent::NoteOff) dst.push_back({at, msg(0x80 | ch, e.note, 0), order++});
            else if (e.type == SeqEvent::Controller) dst.push_back({at, msg(0xB0 | ch, e.note, e.velocity), order++});
            else if (e.type == SeqEvent::Param && o.params) {
                const auto& tr = s.tracks[size_t(e.track)];
                if (e.note < 0 || e.note >= int(tr.autoParams.size())) continue;
                MidiBytes m[4];
                const double norm = e.norm >= 0 ? e.norm : e.velocity / 127.0;
                const int k = paramMidi(s, e.track, e.slot, tr.autoParams[size_t(e.note)], norm, m);
                if (e.curve && !dedupe.pass(e.track, m, k)) continue;
                for (int i = 0; i < k; ++i) dst.push_back({at, m[i], order++});
            }
        }
    }
    ev.clear();
    seq.allNotesOff(ev, 0);
    for (const auto& e : ev) {
        if (e.track < 0 || e.track >= s.trackCount()) continue;
        const int ch = std::max(1, std::min(16, s.tracks[size_t(e.track)].midiChannel)) - 1;
        per[size_t(e.track)].push_back({totalTicks, msg(0x80 | ch, e.note, 0), order++});
    }

    std::vector<std::vector<uint8_t>> bodies;
    {   // tempo track
        std::vector<uint8_t> b;
        putVar(b, 0);
        meta(b, 0x03, o.song ? "MAX Tracker song" : "MAX Tracker pattern " + std::to_string(s.currentPattern + 1));
        putVar(b, 0);
        const uint32_t us = uint32_t(std::lround(60000000.0 / std::max(20.0, std::min(999.0, s.bpm))));
        meta(b, 0x51, std::string{char(us >> 16), char((us >> 8) & 0xff), char(us & 0xff)});
        putVar(b, 0);
        meta(b, 0x58, std::string{4, 2, 24, 8});
        putVar(b, uint32_t(totalTicks));
        meta(b, 0x2f, "");
        bodies.push_back(std::move(b));
    }
    for (int t = 0; t < s.trackCount(); ++t) {
        if (o.onlyTrack ? t != o.track : per[size_t(t)].empty()) continue;
        auto& v = per[size_t(t)];
        std::stable_sort(v.begin(), v.end(), [](const TimedMsg& a, const TimedMsg& b) {
            if (a.tick != b.tick) return a.tick < b.tick;
            const bool oa = (a.m.b[0] & 0xf0) == 0x80, ob = (b.m.b[0] & 0xf0) == 0x80;
            if (oa != ob) return oa;
            return a.order < b.order;
        });
        std::vector<uint8_t> b;
        putVar(b, 0);
        const auto& tr = s.tracks[size_t(t)];
        meta(b, 0x03, tr.ext.enabled && !tr.ext.fxName.empty() ? tr.name + " > " + tr.ext.fxName : tr.name);
        long long last = 0;
        for (const auto& m : v) {
            putVar(b, uint32_t(std::max(0LL, m.tick - last)));
            last = std::max(last, m.tick);
            for (int i = 0; i < m.m.len; ++i) b.push_back(m.m.b[i]);
        }
        putVar(b, uint32_t(std::max(0LL, totalTicks - last)));
        meta(b, 0x2f, "");
        bodies.push_back(std::move(b));
    }
    std::vector<uint8_t> file{'M', 'T', 'h', 'd'};
    put32(file, 6);
    put16(file, 1);
    put16(file, uint16_t(bodies.size()));
    put16(file, uint16_t(ppq));
    for (const auto& b : bodies) chunk(file, b);
    return file;
}

}  // namespace mt
