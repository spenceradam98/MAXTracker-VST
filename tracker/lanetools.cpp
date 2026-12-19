#include "lanetools.hpp"

#include <algorithm>
#include <cmath>
#include <random>

namespace mt::lanes {

namespace {
int clampi(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }
std::vector<Step>* col(Pattern& p, int t) { return t >= 0 && t < int(p.tracks.size()) ? &p.tracks[size_t(t)] : nullptr; }
bool hasNote(const Step& s) { return s.note >= 0; }
int lastRow(const Pattern& p, int t) {
    return t >= 0 && t < int(p.tracks.size()) ? std::max(0, std::min(p.length, int(p.tracks[size_t(t)].size())) - 1) : 0;
}
}  // namespace

int laneMax(int lane) { return lane == Ins ? kBankSlots : 127; }

int get(const Step& s, int lane) {
    if (lane == Ins) return s.inst;
    if (lane == Vol) return s.vol;
    if (isFx(lane)) return s.fxVal(lane - Fx1);
    if (isAuto(lane)) return s.au[size_t(lane - Auto0)];
    return -1;
}

void set(Step& s, int lane, int v) {
    const auto x = int16_t(v < 0 ? -1 : clampi(v, 0, laneMax(lane)));
    if (lane == Ins) s.inst = int16_t(v >= 1 ? clampi(v, 1, kBankSlots) : -1);
    else if (lane == Vol) s.vol = x;
    else if (isFx(lane)) s.fxVal(lane - Fx1) = x;
    else if (isAuto(lane)) s.au[size_t(lane - Auto0)] = x;
}

const char* curveName(Curve c) {
    switch (c) {
        case Curve::Linear: return "LINEAR";
        case Curve::Exp: return "EXPONENTIAL";
        case Curve::Log: return "LOGARITHMIC";
        case Curve::SCurve: return "S-CURVE";
        default: return "?";
    }
}

double curveAt(Curve c, double x) {
    x = std::max(0.0, std::min(1.0, x));
    switch (c) {
        case Curve::Exp: return x * x;
        case Curve::Log: return std::sqrt(x);
        case Curve::SCurve: return x * x * (3 - 2 * x);
        default: return x;
    }
}

void ramp(Pattern& p, int t, int lane, int from, int to, Curve c, int r0, int r1) {
    auto* cl = col(p, t);
    if (!cl || !isValue(lane)) return;
    if (r1 < 0) r1 = lastRow(p, t);
    r0 = clampi(r0, 0, lastRow(p, t));
    r1 = clampi(r1, r0, lastRow(p, t));
    const int n = r1 - r0;
    for (int r = r0; r <= r1; ++r) {
        const double u = n > 0 ? double(r - r0) / double(n) : 0.0;
        set((*cl)[size_t(r)], lane, int(std::lround(from + (to - from) * curveAt(c, u))));
    }
}

void scale(Pattern& p, int t, int lane, double factor, int offset) {
    auto* cl = col(p, t);
    if (!cl || !isValue(lane)) return;
    for (auto& s : *cl)
        if (const int v = get(s, lane); v >= 0) set(s, lane, clampi(int(std::lround(v * factor)) + offset, 0, laneMax(lane)));
}

void flip(Pattern& p, int t, int lane) {
    auto* cl = col(p, t);
    if (!cl || !isValue(lane)) return;
    for (auto& s : *cl)
        if (const int v = get(s, lane); v >= 0) set(s, lane, laneMax(lane) - v);
}

void constant(Pattern& p, int t, int lane, int v) {
    auto* cl = col(p, t);
    if (!cl) return;
    for (int r = 0; r <= lastRow(p, t); ++r) set((*cl)[size_t(r)], lane, v);
}

void randomize(Pattern& p, int t, int lane, int lo, int hi, uint32_t seed, int everyN) {
    auto* cl = col(p, t);
    if (!cl || !isValue(lane)) return;
    std::mt19937 rng(seed);
    if (hi < lo) std::swap(lo, hi);
    std::uniform_int_distribution<int> d(lo, hi);
    everyN = std::max(1, everyN);
    for (int r = 0; r <= lastRow(p, t); ++r) set((*cl)[size_t(r)], lane, r % everyN == 0 ? d(rng) : -1);
}

void clear(Pattern& p, int t, int lane) {
    auto* cl = col(p, t);
    if (!cl) return;
    for (auto& s : *cl) {
        if (lane == Note) { s.note = kNoteEmpty; s.chordN = 0; s.chordSym.clear(); s.drums.fill(0); }
        else if (isFx(lane)) { char* c = s.fxCode(lane - Fx1); c[0] = c[1] = 0; s.fxVal(lane - Fx1) = -1; }
        else set(s, lane, -1);
    }
}

void fxCommand(Pattern& p, int t, int fxIndex, const char* code) {
    auto* cl = col(p, t);
    if (!cl || fxIndex < 0 || fxIndex >= kFxLanes) return;
    for (int r = 0; r <= lastRow(p, t); ++r) {
        char* c = (*cl)[size_t(r)].fxCode(fxIndex);
        c[0] = code && code[0] ? code[0] : 0;
        c[1] = code && code[0] ? code[1] : 0;
        c[2] = 0;
    }
}

void every(Pattern& p, int t, int lane, int everyN, int start, int v) {
    auto* cl = col(p, t);
    if (!cl || !isValue(lane)) return;
    everyN = std::max(1, everyN);
    for (int r = 0; r <= lastRow(p, t); ++r) set((*cl)[size_t(r)], lane, (r - start) % everyN == 0 && r >= start ? v : -1);
}

void rotate(Pattern& p, int t, int lane, int d) {
    auto* cl = col(p, t);
    if (!cl) return;
    const int n = lastRow(p, t) + 1;
    std::vector<int> v(static_cast<size_t>(n));
    for (int r = 0; r < n; ++r) v[size_t(r)] = get((*cl)[size_t(r)], lane);
    for (int r = 0; r < n; ++r) set((*cl)[size_t(((r + d) % n + n) % n)], lane, v[size_t(r)]);
}

void reverseLane(Pattern& p, int t, int lane) {
    auto* cl = col(p, t);
    if (!cl) return;
    const int n = lastRow(p, t) + 1;
    std::vector<int> v(static_cast<size_t>(n));
    for (int r = 0; r < n; ++r) v[size_t(r)] = get((*cl)[size_t(r)], lane);
    for (int r = 0; r < n; ++r) set((*cl)[size_t(r)], lane, v[size_t(n - 1 - r)]);
}

// ---- notes ----------------------------------------------------------------------------------------------------------
void transpose(Pattern& p, int t, int semis) {
    if (auto* cl = col(p, t))
        for (auto& s : *cl)
            if (hasNote(s)) s.note = int16_t(clampi(s.note + semis, 0, 127));
}

namespace {
// what moves with a note when notes move: the pitch, its chord and its RD-9 hits
struct NoteBits { int16_t note; std::array<int8_t, 8> chord; int8_t chordN; std::string sym; };
NoteBits take(const Step& s) { return {s.note, s.chord, s.chordN, s.chordSym}; }
void put(Step& s, const NoteBits& b) { s.note = b.note; s.chord = b.chord; s.chordN = b.chordN; s.chordSym = b.sym; }
void blank(Step& s) { s.note = kNoteEmpty; s.chordN = 0; s.chordSym.clear(); }
}  // namespace

void shiftNotes(Pattern& p, int t, int dir) {
    auto* cl = col(p, t);
    if (!cl) return;
    const int n = lastRow(p, t) + 1;
    std::vector<NoteBits> was;
    std::vector<int> at;
    for (int r = 0; r < n; ++r)
        if (hasNote((*cl)[size_t(r)])) { was.push_back(take((*cl)[size_t(r)])); at.push_back(r); blank((*cl)[size_t(r)]); }
    for (size_t i = 0; i < was.size(); ++i) put((*cl)[size_t(((at[i] + dir) % n + n) % n)], was[i]);
}

void reverseNotes(Pattern& p, int t) {
    auto* cl = col(p, t);
    if (!cl) return;
    std::vector<size_t> at;
    for (size_t r = 0; r < size_t(lastRow(p, t) + 1); ++r)
        if (hasNote((*cl)[r])) at.push_back(r);
    std::vector<NoteBits> pool;
    for (auto r : at) pool.push_back(take((*cl)[r]));
    std::reverse(pool.begin(), pool.end());
    for (size_t i = 0; i < at.size(); ++i) put((*cl)[at[i]], pool[i]);
}

void invertNotes(Pattern& p, int t) {
    auto* cl = col(p, t);
    if (!cl) return;
    long sum = 0, n = 0;
    for (const auto& s : *cl)
        if (hasNote(s)) { sum += s.note; ++n; }
    if (!n) return;
    const int pivot = int(std::lround(double(sum) / double(n)));
    for (auto& s : *cl)
        if (hasNote(s)) s.note = int16_t(clampi(pivot * 2 - s.note, 0, 127));
}

void doubleNotes(Pattern& p, int t) {
    auto* cl = col(p, t);
    if (!cl) return;
    const auto orig = *cl;
    for (int r = 0; r < lastRow(p, t); ++r) {
        const auto& s = orig[size_t(r)];
        if (!hasNote(s) || hasNote(orig[size_t(r + 1)])) continue;
        put((*cl)[size_t(r + 1)], take(s));
        (*cl)[size_t(r + 1)].vol = s.vol;
    }
}

void addNoteOffs(Pattern& p, int t) {
    auto* cl = col(p, t);
    if (!cl) return;
    const auto orig = *cl;
    for (int r = 0; r < lastRow(p, t); ++r) {
        if (!hasNote(orig[size_t(r)])) continue;
        const auto& nx = orig[size_t(r + 1)];
        if (hasNote(nx) || nx.note == kNoteOff) continue;
        (*cl)[size_t(r + 1)].note = kNoteOff;
    }
}

void clearNoteOffs(Pattern& p, int t) {
    if (auto* cl = col(p, t))
        for (auto& s : *cl)
            if (s.note == kNoteOff) s.note = kNoteEmpty;
}

void velocity(Pattern& p, int t, int vol) {
    if (auto* cl = col(p, t))
        for (auto& s : *cl)
            if (hasNote(s)) s.vol = int16_t(clampi(vol, 1, 127));
}

void randomVelocity(Pattern& p, int t, int lo, int hi, uint32_t seed) {
    std::mt19937 rng(seed);
    if (hi < lo) std::swap(lo, hi);
    std::uniform_int_distribution<int> d(lo, hi);
    if (auto* cl = col(p, t))
        for (auto& s : *cl)
            if (hasNote(s)) s.vol = int16_t(clampi(d(rng), 1, 127));
}

void humanize(Pattern& p, int t, int amount, uint32_t seed) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> d(-amount, amount);
    if (auto* cl = col(p, t))
        for (auto& s : *cl)
            if (hasNote(s)) s.vol = int16_t(clampi((s.vol >= 0 ? s.vol : 96) + d(rng), 1, 127));
}

void octaveFold(Pattern& p, int t, int lo, int hi) {
    if (hi - lo < 11) hi = lo + 11;
    if (auto* cl = col(p, t))
        for (auto& s : *cl)
            if (hasNote(s)) {
                int n = s.note;
                while (n < lo) n += 12;
                while (n > hi) n -= 12;
                s.note = int16_t(clampi(n, 0, 127));
            }
}

const std::vector<Scale>& scales() {
    static const std::vector<Scale> k{
        {"MAJOR", 0b101010110101},         {"MINOR", 0b010110101101},          {"DORIAN", 0b011010101101},
        {"PHRYGIAN", 0b010110101011},      {"LYDIAN", 0b101011010101},         {"MIXOLYDIAN", 0b011010110101},
        {"LOCRIAN", 0b010101101011},       {"HARMONIC MINOR", 0b100110101101}, {"MELODIC MINOR", 0b101010101101},
        {"MAJOR PENTATONIC", 0b001010010101}, {"MINOR PENTATONIC", 0b010010101001}, {"BLUES", 0b010011101001},
        {"WHOLE TONE", 0b010101010101},
    };
    return k;
}

int snapToScale(int midi, int root, uint16_t mask) {
    if (!(mask & 0xfff)) return midi;
    auto in = [&](int m) { return (mask >> (((m - root) % 12 + 12) % 12)) & 1; };
    for (int d = 0; d <= 6; ++d) {
        if (in(midi - d)) return clampi(midi - d, 0, 127);
        if (in(midi + d)) return clampi(midi + d, 0, 127);
    }
    return midi;
}

void snap(Pattern& p, int t, int root, uint16_t mask) {
    if (auto* cl = col(p, t))
        for (auto& s : *cl)
            if (hasNote(s)) s.note = int16_t(snapToScale(s.note, root, mask));
}

}  // namespace mt::lanes
