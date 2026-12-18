// Tests for 1.2's core additions (no JUCE): automation curves (shapes, tools, playback), external instruments
// (the MIDI each parameter kind sends), the MIDI file export, and the bridge commands Reaper scripts send.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <map>
#include <string>
#include <vector>

#include "bridge.hpp"
#include "curves.hpp"
#include "midimap.hpp"
#include "sequencer.hpp"
#include "song.hpp"

using namespace mt;
using J = nlohmann::ordered_json;

static int failures = 0, checks = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
        }                                                               \
    } while (0)

static bool near(double a, double b, double eps = 1e-3) { return std::abs(a - b) <= eps; }

struct Ev { SeqEvent e; long long time; };
static std::vector<Ev> run(const Song& s, double seconds, double bpm = 120, double sr = 48000, int block = 512) {
    Sequencer seq;
    std::vector<Ev> all;
    std::vector<SeqEvent> out;
    const double sps = bpm / 60.0 * 4.0 / sr;
    for (long long t = 0; t < (long long)(seconds * sr); t += block) {
        out.clear();
        seq.process(s, true, double(t) * sps, sps, block, out);
        for (auto& e : out) all.push_back({e, t + e.offset});
    }
    return all;
}

// ---- a tiny MIDI file reader for the export test ----------------------------------------------------------------------
struct MidiEv { long long tick; int track; std::vector<uint8_t> b; };
static bool readMidi(const std::vector<uint8_t>& f, int& ntracks, int& ppq, std::vector<MidiEv>& out, std::vector<std::string>& names) {
    size_t p = 0;
    auto u32 = [&](size_t at) { return (uint32_t(f[at]) << 24) | (uint32_t(f[at + 1]) << 16) | (uint32_t(f[at + 2]) << 8) | f[at + 3]; };
    auto u16 = [&](size_t at) { return (uint32_t(f[at]) << 8) | f[at + 1]; };
    if (f.size() < 14 || std::string(f.begin(), f.begin() + 4) != "MThd") return false;
    ntracks = int(u16(10));
    ppq = int(u16(12));
    p = 14;
    for (int t = 0; t < ntracks; ++t) {
        if (p + 8 > f.size() || std::string(f.begin() + long(p), f.begin() + long(p) + 4) != "MTrk") return false;
        const size_t len = u32(p + 4);
        size_t q = p + 8;
        const size_t end = q + len;
        long long tick = 0;
        uint8_t run = 0;
        bool sawEnd = false;
        while (q < end) {
            uint32_t d = 0;
            uint8_t c;
            do { c = f[q++]; d = (d << 7) | (c & 0x7f); } while (c & 0x80);
            tick += d;
            uint8_t st = f[q];
            if (st == 0xff) {
                const uint8_t type = f[q + 1];
                q += 2;
                uint32_t l = 0;
                do { c = f[q++]; l = (l << 7) | (c & 0x7f); } while (c & 0x80);
                if (type == 0x03) names.push_back(std::string(f.begin() + long(q), f.begin() + long(q + l)));
                if (type == 0x2f) sawEnd = true;
                q += l;
                continue;
            }
            if (st & 0x80) { run = st; ++q; }
            const int hi = run & 0xf0;
            const int n = (hi == 0xc0 || hi == 0xd0) ? 1 : 2;
            MidiEv e{tick, t, {run}};
            for (int i = 0; i < n; ++i) e.b.push_back(f[q++]);
            out.push_back(e);
        }
        if (!sawEnd) return false;
        p = end;
    }
    return p == f.size();
}

// --bridge-dir DIR: applies every *.cmd.json the Reaper scripts wrote there (tests/reaper_mock.lua) to a fresh
// song and checks the plug-in accepts all of it
static int checkBridgeDir(const std::string& dir) {
    namespace fs = std::filesystem;
    int files = 0;
    for (const auto& f : fs::directory_iterator(dir)) {
        const std::string name = f.path().filename().string();
        if (name.size() < 9 || name.substr(name.size() - 9) != ".cmd.json") continue;
        std::ifstream in(f.path());
        std::stringstream ss;
        ss << in.rdbuf();
        const J cmd = J::parse(ss.str(), nullptr, false);
        CHECK(!cmd.is_discarded());
        if (cmd.is_discarded()) continue;
        Song s = Song::blank(8, 16);
        const auto r = applyBridgeCommand(s, cmd);
        if (!r.ok) std::printf("FAIL %s: %s\n", name.c_str(), r.message.c_str());
        CHECK(r.ok);
        // what the script linked arrives with the numbers it chose
        for (const auto& c : cmd["commands"]) {
            std::vector<J> tracks;
            if (c["cmd"] == "track") tracks.push_back(c);
            if (c["cmd"] == "tracks") for (const auto& t : c["tracks"]) tracks.push_back(t);
            for (size_t i = 0; i < tracks.size(); ++i) {
                const auto& t = tracks[i];
                if (!t.contains("external") || !t["external"].contains("params")) continue;
                const int ti = c["cmd"] == "track" ? t["track"].get<int>() - 1 : int(i);
                const auto& ext = s.tracks[size_t(ti)].ext;
                CHECK(ext.enabled && ext.params.size() == t["external"]["params"].size());
                for (size_t k = 0; k < ext.params.size(); ++k) {
                    CHECK(ext.params[k].number == t["external"]["params"][k]["number"].get<int>());
                    CHECK(ext.params[k].fxParam == t["external"]["params"][k]["fxParam"].get<int>());
                }
                if (t.value("lanesForParams", false))
                    CHECK(int(s.tracks[size_t(ti)].autoParams.size()) == std::min<int>(kAutoLanes, int(ext.params.size())));
            }
        }
        std::printf("  %s: %s\n", name.c_str(), r.message.c_str());
        ++files;
    }
    CHECK(files > 0);
    std::printf("bridge files: %d, %d checks, %d failed\n", files, checks, failures);
    return failures ? 1 : 0;
}

int main(int argc, char** argv) {
    if (argc > 2 && std::string(argv[1]) == "--bridge-dir") return checkBridgeDir(argv[2]);
    // ---- the envelope ----
    {
        Envelope e;
        e.pts = {{0, 0, 0, false}, {4, 1, 0, false}, {8, 0.5f, 0, true}, {12, 0, 0, false}};
        CHECK(near(e.at(-1), 0));
        CHECK(near(e.at(2), 0.5));
        CHECK(near(e.at(4), 1));
        CHECK(near(e.at(10), 0.5));     // held
        CHECK(near(e.at(11.99), 0.5));
        CHECK(near(e.at(12), 0));
        CHECK(near(e.at(99), 0));
        // tension bends the line but keeps the ends
        CHECK(near(shapeSegment(0, 1, 0, 0.8f), 0) && near(shapeSegment(0, 1, 1, 0.8f), 1));
        CHECK(shapeSegment(0, 1, 0.5f, 0.8f) < 0.4f);   // slow start
        CHECK(shapeSegment(0, 1, 0.5f, -0.8f) > 0.6f);  // fast start
        // a jump: two points at one x
        Envelope j;
        j.pts = {{0, 0, 0, false}, {4, 1, 0, false}, {4, 0, 0, false}, {8, 1, 0, false}};
        CHECK(near(j.at(3.999), 1, 0.01) && near(j.at(4), 0) && near(j.at(6), 0.5));
    }
    // ---- every shape: inside the range, from x0 to x1, ordered ----
    for (int si = 0; si < int(Shape::Count); ++si) {
        const Shape sh = Shape(si);
        ShapeOptions o;
        o.x0 = 2; o.x1 = 14; o.cycles = 4; o.lo = 0.2f; o.hi = 0.8f; o.amount = 0.6f; o.seed = 7;
        auto pts = makeShape(sh, o);
        bool ok = pts.size() >= 2, inside = true, ordered = true;
        for (size_t i = 0; i < pts.size(); ++i) {
            inside = inside && pts[i].y >= 0.2f - 1e-4f && pts[i].y <= 0.8f + 1e-4f && pts[i].x >= 2 - 1e-3f && pts[i].x <= 14 + 1e-3f;
            if (i) ordered = ordered && pts[i].x >= pts[i - 1].x - 1e-6f;
        }
        if (!(ok && inside && ordered)) std::printf("  shape %s: %zu points\n", shapeName(sh), pts.size());
        CHECK(ok && inside && ordered);
        CHECK(near(pts.front().x, 2, 1e-3) && near(pts.back().x, 14, 1e-3));
        CHECK(shapeFromName(shapeName(sh)) == sh);
    }
    {
        ShapeOptions o;
        o.x0 = 0; o.x1 = 16; o.cycles = 4;
        Envelope e;
        e.pts = makeShape(Shape::Sine, o);
        CHECK(near(e.at(0), 0.5, 0.02) && near(e.at(1), 1.0, 0.02) && near(e.at(3), 0.0, 0.02) && near(e.at(5), 1.0, 0.02));
        e.pts = makeShape(Shape::SawUp, o);
        CHECK(near(e.at(0), 0, 0.01) && near(e.at(2), 0.5, 0.01) && near(e.at(3.99), 1, 0.02) && near(e.at(4.0), 0, 0.01));
        e.pts = makeShape(Shape::Square, o);
        CHECK(near(e.at(0.5), 1) && near(e.at(2.5), 0) && near(e.at(4.5), 1));
        o.phase = 0.25;
        e.pts = makeShape(Shape::Square, o);  // a quarter cycle later: high from 3 to 5
        CHECK(near(e.at(0.5), 1) && near(e.at(1.5), 0) && near(e.at(3.5), 1));
        o.phase = 0;
        o.amount = 0.25f;
        e.pts = makeShape(Shape::Pulse, o);
        CHECK(near(e.at(0.5), 1) && near(e.at(1.5), 0));
        o.cycles = 8; o.amount = 3.0f / 8.0f;
        e.pts = makeShape(Shape::Euclid, o);  // 3 of 8: x . . x . . x .
        int on = 0;
        for (int i = 0; i < 8; ++i) on += e.at(i * 2 + 0.5) > 0.5f;
        CHECK(on == 3);
        o.cycles = 4; o.amount = 0.5f;
        e.pts = makeShape(Shape::StairsUp, o);
        CHECK(near(e.at(1), 0) && near(e.at(5), 1.0 / 3) && near(e.at(15), 1));
        // random shapes repeat with the same seed and differ with another
        o.cycles = 8; o.seed = 3;
        auto a = makeShape(Shape::RandomSH, o), b = makeShape(Shape::RandomSH, o);
        o.seed = 4;
        auto c = makeShape(Shape::RandomSH, o);
        CHECK(a.size() == b.size() && near(a[1].y, b[1].y) && !near(a[1].y, c[1].y, 1e-6));
    }
    // ---- tools ----
    {
        ShapeOptions o;
        o.x0 = 0; o.x1 = 16;
        Envelope e;
        e.pts = makeShape(Shape::RampUp, o);
        invert(e, 0, 16);
        CHECK(near(e.at(0), 1) && near(e.at(16), 0));
        reverse(e, 0, 16);
        CHECK(near(e.at(0), 0) && near(e.at(16), 1) && near(e.at(4), 0.25));
        scaleRange(e, 0, 16, 0.5f, 1.f);
        CHECK(near(e.at(0), 0.5) && near(e.at(16), 1));
        offset(e, 0, 16, 0.25f);
        CHECK(near(e.at(0), 0.75) && near(e.at(16), 1));  // clamped
        // reverse keeps a held stair's values in time order, backwards
        Envelope st = fromSteps({10, 20, 30, 40});
        st.pts.push_back({4, 40.f / 127.f, 0, false});
        reverse(st, 0, 4);
        CHECK(near(st.at(0.5) * 127, 40, 0.6) && near(st.at(1.5) * 127, 30, 0.6) && near(st.at(3.5) * 127, 10, 0.6));
        // quantize
        Envelope q;
        q.pts = {{0.3f, 0.12f, 0, false}, {3.7f, 0.88f, 0, false}};
        quantizeX(q, 0, 16, 1);
        quantizeY(q, 0, 16, 5);
        CHECK(near(q.pts[0].x, 0) && near(q.pts[1].x, 4) && near(q.pts[0].y, 0) && near(q.pts[1].y, 1));
        // thin: a dense straight line becomes its two ends
        Envelope l;
        for (int i = 0; i <= 100; ++i) l.pts.push_back({float(i) * 0.16f, float(i) / 100.f, 0, false});
        thin(l, 0, 16, 0.001f);
        CHECK(l.pts.size() == 2);
        // smooth rounds a square's corners but keeps its middle
        Envelope sq;
        o.cycles = 2;
        sq.pts = makeShape(Shape::Square, o);
        smooth(sq, 0, 16, 0.5f);
        CHECK(near(sq.at(2), 1, 0.05) && sq.at(4.1) > 0.05f && sq.at(4.1) < 0.95f);
        // shift wraps, repeat fills
        Envelope sh;
        sh.pts = {{0, 0, 0, true}, {8, 1, 0, true}, {16, 1, 0, false}};
        shiftTime(sh, 4, 16);
        CHECK(near(sh.at(2), 1) && near(sh.at(6), 0) && near(sh.at(13), 1));
        Envelope rp;
        o.cycles = 1;
        o.x0 = 0; o.x1 = 4;
        rp.pts = makeShape(Shape::RampUp, o);
        repeatRange(rp, 0, 4, 16);
        CHECK(near(rp.at(2), 0.5) && near(rp.at(10), 0.5) && near(rp.at(14), 0.5));
        Envelope str;
        str.pts = makeShape(Shape::RampUp, o);  // 0..4
        stretch(str, 0, 4, 2.0);
        CHECK(near(str.at(4), 0.5) && near(str.at(8), 1));
        // bake / from steps
        auto v = bakeToSteps(rp, 16);
        CHECK(v.size() == 16 && v[0] == 0 && v[2] == 64 && v[8] == 0);
        Envelope fs = fromSteps({-1, 127, -1, 0});
        CHECK(fs.pts.size() == 2 && near(fs.at(2), 1) && near(fs.at(3), 0));
        randomize(fs, 0, 16, 0.5f, 9);
        CHECK(fs.pts[0].y >= 0 && fs.pts[0].y <= 1);
    }
    // ---- curves in the project file ----
    {
        Song s = Song::blank(2, 16);
        s.addAutoLane(1, "cutoff");
        ShapeOptions o;
        o.x0 = 0; o.x1 = 16; o.cycles = 2;
        s.patterns[0].curves[1][0].pts = makeShape(Shape::Triangle, o);
        s.tracks[0].ext.enabled = true;
        s.tracks[0].ext.fxName = "VST3i: Serum 2 (Xfer Records)";
        s.tracks[0].ext.program = 5;
        s.tracks[0].ext.params = {{"Cutoff", ExtParam::CC, 74, 12}, {"Fine", ExtParam::CC14, 3, 13}, {"Bend", ExtParam::PitchBend, 0, -1}};
        s.tracks[0].autoParams = {extParamId(0), extParamId(2)};
        const auto j = songToJson(s);
        Song r = songFromJson(J::parse(j.dump()));
        CHECK(r.patterns[0].curve(1, 0) != nullptr && r.patterns[0].curves[1][0].pts.size() == s.patterns[0].curves[1][0].pts.size());
        CHECK(r.patterns[0].curve(1, 0) && near(r.patterns[0].curve(1, 0)->at(4), 1));
        CHECK(r.tracks[0].ext.enabled && r.tracks[0].ext.fxName == s.tracks[0].ext.fxName && r.tracks[0].ext.program == 5);
        CHECK(r.tracks[0].ext.params.size() == 3 && r.tracks[0].ext.params[1].kind == ExtParam::CC14 && r.tracks[0].ext.params[0].fxParam == 12);
        CHECK(r.laneLabel(0, 0) == "Cutoff" && r.laneLabel(0, 1) == "Bend");
        // removing a lane moves the curves up with it
        r.addAutoLane(1, "reso");
        r.patterns[0].curves[1][1].pts = {{0, 0.3f, 0, false}};
        r.removeAutoLane(1, 0);
        CHECK(r.patterns[0].curve(1, 0) && near(r.patterns[0].curve(1, 0)->at(5), 0.3) && !r.patterns[0].curve(1, 1));
        // removing a track takes its curves
        r.removeTrack(0);
        CHECK(r.patterns[0].curves.size() == 1);
        CHECK(extFreeCcs().size() > 40 && extFreeCcs()[0] == 3);
    }
    // ---- curve playback: continuous, only when the value moves, replacing the lane's steps ----
    {
        Song s = Song::blank(1, 16);
        s.addAutoLane(0, "cutoff");
        s.patterns[0].at(0, 0).au[0] = 100;  // replaced by the curve
        ShapeOptions o;
        o.x0 = 0; o.x1 = 16;
        s.patterns[0].curves[0][0].pts = makeShape(Shape::RampUp, o);
        auto ev = run(s, 1.98);  // one 16-step pass at 120 BPM (2 s)
        std::vector<Ev> pv;
        for (auto& e : ev)
            if (e.e.type == SeqEvent::Param) pv.push_back(e);
        CHECK(pv.size() > 400);
        bool rising = true, allCurve = true;
        for (size_t i = 1; i < pv.size(); ++i) {
            rising = rising && pv[i].e.norm > pv[i - 1].e.norm && pv[i].time >= pv[i - 1].time;
            allCurve = allCurve && pv[i].e.curve;
        }
        CHECK(rising && allCurve);
        CHECK(!pv.empty() && near(pv.front().e.norm, 0, 0.01) && pv.front().time == 0);
        // halfway through (step 8 = 1 s) the value is 0.5
        bool mid = false;
        for (auto& e : pv)
            if (std::abs(e.time - 48000) < 200) mid = mid || near(e.e.norm, 0.5, 0.01);
        CHECK(mid);
        // a flat curve sends once
        s.patterns[0].curves[0][0].pts = {{0, 0.4f, 0, false}, {16, 0.4f, 0, false}};
        int n = 0;
        for (auto& e : run(s, 2.0))
            n += e.e.type == SeqEvent::Param;
        CHECK(n == 1);
    }
    // ---- external instruments: what each parameter kind sends ----
    {
        Song s = Song::externalLayout(2);
        CHECK(s.trackCount() == 2 && s.tracks[1].ext.enabled && s.tracks[1].midiChannel == 2);
        auto& tr = s.tracks[1];
        tr.ext.params = {{"Cut", ExtParam::CC, 74, -1}, {"Fine", ExtParam::CC14, 3, -1}, {"Bend", ExtParam::PitchBend, 0, -1},
                         {"Press", ExtParam::Aftertouch, 0, -1}, {"Prog", ExtParam::Program, 0, -1}, {"Deep", ExtParam::NRPN, 300, -1}};
        tr.ext.program = 9;
        tr.ext.bankMsb = 2;
        MidiBytes m[4];
        CHECK(paramMidi(s, 1, -1, extParamId(0), 1.0, m) == 1 && m[0].b[0] == 0xB1 && m[0].b[1] == 74 && m[0].b[2] == 127);
        CHECK(paramMidi(s, 1, -1, extParamId(1), 0.5, m) == 2 && m[0].b[1] == 3 && m[0].b[2] == 64 && m[1].b[1] == 35 && m[1].b[2] == 0);
        CHECK(paramMidi(s, 1, -1, extParamId(2), 0.5, m) == 1 && m[0].b[0] == 0xE1 && m[0].b[1] == 0 && m[0].b[2] == 64);
        CHECK(paramMidi(s, 1, -1, extParamId(3), 0.0, m) == 1 && m[0].b[0] == 0xD1 && m[0].len == 2);
        CHECK(paramMidi(s, 1, -1, extParamId(4), 1.0, m) == 1 && m[0].b[0] == 0xC1 && m[0].b[1] == 127);
        CHECK(paramMidi(s, 1, -1, extParamId(5), 1.0, m) == 4 && m[0].b[1] == 99 && m[0].b[2] == 2 && m[1].b[1] == 98 && m[1].b[2] == 44 &&
              m[2].b[1] == 6 && m[2].b[2] == 127);
        CHECK(paramMidi(s, 1, -1, extParamId(9), 1.0, m) == 0);
        CHECK(startMidi(tr, m) == 2 && m[0].b[0] == 0xB1 && m[0].b[1] == 0 && m[0].b[2] == 2 && m[1].b[0] == 0xC1 && m[1].b[1] == 9);
        // an engine parameter with a reserved CC
        Song e = Song::blank(1, 16);
        CHECK(paramMidi(e, 0, -1, "cutoff", 1.0, m) == 1 && m[0].b[0] == 0xB0 && m[0].b[2] == 127);
    }
    // ---- the MIDI file ----
    {
        Song s = Song::externalLayout(2, 16);
        s.bpm = 140;
        s.tracks[0].name = "BASS";
        s.tracks[0].ext.fxName = "Serum";
        s.tracks[0].ext.program = 3;
        s.tracks[0].ext.params = {{"Cutoff", ExtParam::CC, 20, -1}};
        s.tracks[0].autoParams = {extParamId(0)};
        s.patterns[0].at(0, 0).note = 36;
        s.patterns[0].at(0, 0).vol = 100;
        s.patterns[0].at(0, 4).note = 48;
        s.patterns[0].at(1, 8).note = 60;
        ShapeOptions o;
        o.x0 = 0; o.x1 = 16;
        s.patterns[0].curves[0][0].pts = makeShape(Shape::RampUp, o);
        MidiExportOptions mo;
        mo.ppq = 960;
        const auto f = exportMidi(s, mo);
        int nt = 0, ppq = 0;
        std::vector<MidiEv> ev;
        std::vector<std::string> names;
        CHECK(readMidi(f, nt, ppq, ev, names));
        CHECK(nt == 3 && ppq == 960);
        CHECK(names.size() == 3 && names[1] == "BASS > Serum" && names[2] == "TRK02");
        int ons = 0, offs = 0, ccs = 0, pcs = 0;
        long long firstOn = -1, secondOn = -1, lastCc = -1;
        int lastCcVal = -1;
        for (auto& e : ev) {
            const int hi = e.b[0] & 0xf0;
            if (hi == 0x90 && e.b[2] > 0) {
                ++ons;
                if (e.track == 1 && e.b[1] == 36) firstOn = e.tick;
                if (e.track == 1 && e.b[1] == 48) secondOn = e.tick;
                if (e.track == 2) CHECK(e.b[0] == 0x91 && e.tick == 8 * 240);
            }
            if (hi == 0x80) ++offs;
            if (hi == 0xb0 && e.b[1] == 20) { ++ccs; lastCc = e.tick; lastCcVal = e.b[2]; }
            if (hi == 0xc0) { ++pcs; CHECK(e.b[1] == 3 && e.tick == 0); }
        }
        CHECK(ons == 3 && offs == 3 && pcs == 1);
        CHECK(firstOn == 0 && secondOn == 4 * 240);
        CHECK(ccs >= 100 && ccs <= 128 + 1 && lastCc < 16 * 240 && lastCcVal >= 125);
        // tempo meta: 140 BPM
        CHECK(f.size() > 40);
        // one pattern of another track only
        mo.onlyTrack = true;
        mo.track = 1;
        int nt2 = 0;
        ev.clear(); names.clear();
        CHECK(readMidi(exportMidi(s, mo), nt2, ppq, ev, names) && nt2 == 2);
    }
    // ---- bridge commands ----
    {
        Song s = Song::blank(8, 16);
        auto r = applyBridgeCommand(s, J::parse(R"J({"cmd":"layout","layout":"single","seq":4,"mode":"MIDI OUT"})J"));
        CHECK(r.ok && r.replaced && r.seq == 4 && r.mode == 1 && s.trackCount() == 1 && s.tracks[0].ext.enabled && s.tracks[0].midiChannel == 1);
        r = applyBridgeCommand(s, J::parse(R"J({"cmd":"track","track":1,"name":"LEAD","external":{"fxName":"VST3i: Vital (Vital Audio)",
            "params":[{"name":"Filter 1 Cutoff","fxParam":40},{"name":"Macro 1","fxParam":3},{"name":"Bend","kind":"PB"},
                      {"name":"Res","number":71,"fxParam":41}]},"lanesForParams":true})J"));
        CHECK(r.ok && r.soundsChanged);
        const auto& p = s.tracks[0].ext.params;
        CHECK(p.size() == 4 && p[0].number == 3 && p[1].number == 5 && p[2].kind == ExtParam::PitchBend && p[3].number == 71 && p[0].fxParam == 40);
        CHECK(s.tracks[0].autoParams.size() == 4 && s.tracks[0].autoParams[3] == "ext:3" && s.tracks[0].name == "LEAD");
        r = applyBridgeCommand(s, J::parse(R"J({"cmd":"curve","track":1,"param":"Macro 1","units":"qn","points":[[0,0],[1,1,0,1],[2,0]],"loop":true})J"));
        CHECK(r.ok && s.patterns[0].curve(0, 1) && near(s.patterns[0].curve(0, 1)->at(4.5), 1) && near(s.patterns[0].curve(0, 1)->at(10), 0.5));
        // multi layout with MAX engines on some tracks, by preset name
        r = applyBridgeCommand(s, J::parse(R"J({"commands":[{"cmd":"layout","layout":"multi","tracks":3,"external":false},
            {"cmd":"tracks","tracks":[{"name":"KICK","engine":"tr808","ownOutput":true},{"name":"BASS","engine":"juno106","preset":"2"},
                                       {"name":"PAD","external":{"fxName":"Diva"}}]}],"seq":9})J"));
        CHECK(r.ok && r.seq == 9 && s.trackCount() == 3 && s.tracks[0].own.engine == "tr808" && s.tracks[0].ownOutput &&
              s.tracks[1].own.engine == "juno106" && s.tracks[1].own.preset == 1 && s.tracks[2].ext.enabled && !s.tracks[0].ext.enabled);
        r = applyBridgeCommand(s, J::parse(R"J({"cmd":"track","track":2,"engine":"juno106","preset":"no such preset"})J"));
        CHECK(!r.ok);
        r = applyBridgeCommand(s, J::parse(R"J({"cmd":"nonsense"})J"));
        CHECK(!r.ok);
        r = applyBridgeCommand(s, J::parse(R"J([1,2])J"));
        CHECK(!r.ok);
        // the state file
        BridgeInfo info;
        info.id = "MT-000042";
        info.mode = 2;
        info.lastSeq = 9;
        const auto st = bridgeState(s, info);
        CHECK(st["id"] == "MT-000042" && st["mode"] == "SYNTHS + MIDI" && st["tracks"].size() == 3);
        CHECK(st["tracks"][0]["outputPins"][0] == 3 && st["tracks"][1]["outputPins"][0] == 1 && st["tracks"][2]["engine"] == "external");
        CHECK(st["tracks"][1]["preset"].is_string() && st["lastCommand"]["seq"] == 9);
    }

    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
