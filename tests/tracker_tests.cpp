// Tests for the tracker core (no JUCE): notes, project files, the sequencer's timing and step semantics, and every
// instrument making sound.   max_tracker_tests [path/to/app_project.json]
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "bridge.hpp"
#include "instruments.hpp"
#include "lanetools.hpp"
#include "presets.hpp"
#include "rack.hpp"
#include "sequencer.hpp"
#include "song.hpp"

using namespace mt;

static int failures = 0, checks = 0;
#define CHECK(cond)                                                                \
    do {                                                                           \
        ++checks;                                                                  \
        if (!(cond)) {                                                             \
            ++failures;                                                            \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);            \
        }                                                                          \
    } while (0)

// Runs the sequencer over `seconds` in blocks; returns every event with its absolute sample time in `time`.
struct Ev { SeqEvent e; long long time; };
static std::vector<Ev> run(const Song& s, double seconds, double bpm = 120, double sr = 48000, int block = 512, double startStep = 0,
                           Sequencer* seqIn = nullptr) {
    Sequencer local;
    Sequencer& seq = seqIn ? *seqIn : local;
    std::vector<Ev> all;
    std::vector<SeqEvent> out;
    const double sps = bpm / 60.0 * 4.0 / sr;
    const long long total = (long long)(seconds * sr);
    for (long long t = 0; t < total; t += block) {
        out.clear();
        seq.process(s, true, startStep + double(t) * sps, sps, block, out);
        for (auto& e : out) all.push_back({e, t + e.offset});
    }
    return all;
}

static std::vector<Ev> filter(const std::vector<Ev>& v, SeqEvent::Type type, int track = -1) {
    std::vector<Ev> o;
    for (auto& e : v)
        if (e.e.type == type && (track < 0 || e.e.track == track)) o.push_back(e);
    return o;
}

static float renderPeak(Instrument& ins, int note, float level, double sr = 48000, int frames = 24000) {
    ins.prepare(sr);
    ins.setBpm(120);
    std::vector<float> L(512), R(512);
    float peak = 0;
    ins.noteOn(note, level);
    for (int done = 0; done < frames; done += 512) {
        std::fill(L.begin(), L.end(), 0.f);
        std::fill(R.begin(), R.end(), 0.f);
        if (done == frames / 2) ins.noteOff(note);
        ins.process(L.data(), R.data(), 512);
        for (int k = 0; k < 512; ++k) {
            if (!std::isfinite(L[size_t(k)]) || !std::isfinite(R[size_t(k)])) return -1;
            peak = std::max(peak, std::max(std::abs(L[size_t(k)]), std::abs(R[size_t(k)])));
        }
    }
    return peak;
}

int main(int argc, char** argv) {
    // ---- notes ----
    CHECK(noteName(60) == "C-4");
    CHECK(noteName(61) == "C#4");
    CHECK(noteName(0) == "C--1");
    for (int m = 0; m < 128; ++m) CHECK(parseNote(noteName(m)) == m);
    CHECK(parseNote("off") == kNoteOff);
    CHECK(parseNote("---") == kNoteEmpty);
    CHECK(parseNote("C4") == kNoteEmpty);  // the app needs 3 characters too

    // ---- base64 / wav ----
    {
        SampleData sd;
        sd.rate = 44100;
        sd.ch.assign(1, std::vector<float>(4410));
        for (size_t i = 0; i < sd.ch[0].size(); ++i) sd.ch[0][i] = 0.5f * float(std::sin(2 * M_PI * 261.6 * double(i) / 44100.0));
        const auto b64 = encodeWav16(sd);
        const auto bytes = base64Decode(b64);
        auto back = decodeWav(bytes.data(), bytes.size());
        CHECK(back && back->frames() == 4410 && std::abs(back->rate - 44100) < 1e-9);
        CHECK(back && std::abs(back->ch[0][100] - sd.ch[0][100]) < 1e-3);
    }

    // ---- sequencer timing: 120 BPM, 48 kHz → a step is 6000 samples ----
    {
        Song s = Song::blank(2, 16);
        s.patterns[0].at(0, 0).note = 60;
        s.patterns[0].at(0, 4).note = 62;
        s.patterns[0].at(0, 4).vol = 100;
        s.patterns[0].at(1, 1).note = 48;
        auto ev = run(s, 2.1);  // 16.8 steps: the pattern loops once
        auto on = filter(ev, SeqEvent::NoteOn, 0), off = filter(ev, SeqEvent::NoteOff, 0);
        CHECK(on.size() == 3);
        if (on.size() >= 3) {
            CHECK(on[0].time == 0 && on[0].e.note == 60 && on[0].e.velocity == 96);
            CHECK(std::abs(on[0].e.level - 64.f / 255.f) < 1e-6);
            CHECK(on[1].time == 24000 && on[1].e.note == 62 && on[1].e.velocity == 100);
            CHECK(std::abs(on[1].e.level - 100.f / 255.f) < 1e-6);
            CHECK(on[2].time == 96000);  // loop
        }
        CHECK(!off.empty() && off[0].time == 5400);  // 90% of the step
        auto on1 = filter(ev, SeqEvent::NoteOn, 1);
        CHECK(!on1.empty() && on1[0].time == 6000);
        // block size must not matter
        auto ev2 = run(s, 2.1, 120, 48000, 97);
        CHECK(ev2.size() == ev.size());
        bool same = ev2.size() == ev.size();
        for (size_t i = 0; same && i < ev.size(); ++i) same = ev[i].time == ev2[i].time && ev[i].e.note == ev2[i].e.note;
        CHECK(same);
        // host tempo: 90 BPM → a step is 8000 samples
        auto ev3 = filter(run(s, 1.0, 90), SeqEvent::NoteOn, 0);
        CHECK(ev3.size() >= 2 && ev3[1].time == 32000);
        // starting mid-pattern (host started at bar 1 beat 2 = step 4)
        auto ev4 = filter(run(s, 0.2, 120, 48000, 512, 4.0), SeqEvent::NoteOn, 0);
        CHECK(!ev4.empty() && ev4[0].time == 0 && ev4[0].e.note == 62);
    }

    // ---- song mode, pattern mode ----
    {
        Song s = Song::blank(1, 16);
        s.addPattern(8);
        s.patterns[0].at(0, 0).note = 60;
        s.patterns[1].at(0, 0).note = 72;
        s.order = {0, 1, 1};
        s.songMode = true;
        auto on = filter(run(s, 4.1), SeqEvent::NoteOn);
        CHECK(on.size() >= 4);
        if (on.size() >= 4) {
            CHECK(on[0].e.note == 60 && on[0].time == 0);
            CHECK(on[1].e.note == 72 && on[1].time == 16 * 6000);
            CHECK(on[2].e.note == 72 && on[2].time == 24 * 6000);
            CHECK(on[3].e.note == 60 && on[3].time == 32 * 6000);  // song loops
        }
        int p, st, oi;
        Sequencer::locate(s, 20, p, st, oi);
        CHECK(p == 1 && st == 4 && oi == 1);
        s.songMode = false;
        s.currentPattern = 1;
        auto on2 = filter(run(s, 1.5), SeqEvent::NoteOn);
        CHECK(on2.size() == 2 && on2[0].e.note == 72 && on2[1].time == 8 * 6000);
    }

    // ---- step semantics: OFF, HOLD, RT, PR, SD, GL, chords, drums, CC, mute / solo ----
    {
        Song s = Song::blank(6, 16);
        auto& P = s.patterns[0];
        P.at(0, 0).note = 60; std::snprintf(P.at(0, 0).fx1, 3, "RT"); P.at(0, 0).fv1 = 0;          // 2 hits
        P.at(1, 0).note = 60; P.at(1, 0).pr = 0;                                                     // never
        P.at(2, 0).note = 60; std::snprintf(P.at(2, 0).fx2, 3, "SD"); P.at(2, 0).fv2 = 127;        // +0.9 step
        P.at(3, 0).note = 48; P.at(3, 0).chordN = 3; P.at(3, 0).chord = {0, 3, 7};
        P.at(4, 0).drums[0] = 120; P.at(4, 0).drums[7] = 80;
        P.at(5, 0).note = 50; P.at(5, 0).cc1 = 74; P.at(5, 0).ccv1 = 33;
        s.tracks[5].hold = true;
        P.at(5, 6).note = kNoteOff;
        auto ev = run(s, 1.0);
        auto rt = filter(ev, SeqEvent::NoteOn, 0);
        CHECK(rt.size() == 2 && rt.size() == 2 && rt[1].time == 3000);
        CHECK(filter(ev, SeqEvent::NoteOn, 1).empty());
        auto sd = filter(ev, SeqEvent::NoteOn, 2);
        CHECK(sd.size() == 1 && sd[0].time == 5400);
        auto ch = filter(ev, SeqEvent::NoteOn, 3);
        CHECK(ch.size() == 3 && ch[0].e.note == 48 && ch[1].e.note == 51 && ch[2].e.note == 55);
        auto dr = filter(ev, SeqEvent::NoteOn, 4);
        CHECK(dr.size() == 2 && dr[0].e.note == 36 && dr[0].e.velocity == 120 && dr[1].e.note == 42);
        auto cc = filter(ev, SeqEvent::Controller, 5);
        CHECK(cc.size() == 1 && cc[0].e.note == 74 && cc[0].e.velocity == 33);
        auto hoff = filter(ev, SeqEvent::NoteOff, 5);
        CHECK(hoff.size() == 1 && hoff[0].time == 6 * 6000);  // HOLD: until the OFF
        // mute / solo
        s.tracks[0].mute = true;
        CHECK(filter(run(s, 0.5), SeqEvent::NoteOn, 0).empty());
        s.tracks[0].mute = false;
        s.tracks[3].solo = true;
        auto solo = filter(run(s, 0.5), SeqEvent::NoteOn);
        bool onlyThree = !solo.empty();
        for (auto& e : solo) onlyThree = onlyThree && e.e.track == 3;
        CHECK(onlyThree);
    }
    {
        // GL: the gate reaches 8% into the next step; the same pitch next step must not be cut by the late off
        Song s = Song::blank(1, 16);
        s.patterns[0].at(0, 0).note = 60; std::snprintf(s.patterns[0].at(0, 0).fx1, 3, "GL");
        s.patterns[0].at(0, 1).note = 60;
        auto ev = run(s, 0.3);
        // order: on@0, off@6000 (moved up from 6480), on@6000, off@11400
        int ons = 0, offs = 0;
        long long lastOn = -1, lastOff = -1;
        for (auto& e : ev) {
            if (e.e.type == SeqEvent::NoteOn) { ++ons; lastOn = e.time; }
            if (e.e.type == SeqEvent::NoteOff) { ++offs; lastOff = e.time; }
        }
        CHECK(ons == 2 && offs == 2 && lastOn == 6000 && lastOff == 11400);
        bool offBeforeOn = false;
        for (size_t i = 0; i + 1 < ev.size(); ++i)
            if (ev[i].e.type == SeqEvent::NoteOff && ev[i].time == 6000 && ev[i + 1].e.type == SeqEvent::NoteOn) offBeforeOn = true;
        CHECK(offBeforeOn);
    }
    {
        // a jump (host loop) releases what sounds
        Song s = Song::blank(1, 16);
        s.tracks[0].hold = true;
        s.patterns[0].at(0, 0).note = 60;
        Sequencer seq;
        std::vector<SeqEvent> out;
        const double sps = 120 / 60.0 * 4 / 48000;
        seq.process(s, true, 0, sps, 512, out);
        CHECK(out.size() == 1 && out[0].type == SeqEvent::NoteOn);
        out.clear();
        seq.process(s, true, 512 * sps, sps, 512, out);
        CHECK(out.empty());
        out.clear();
        seq.process(s, true, 8.0, sps, 512, out);  // jumped
        CHECK(out.size() == 1 && out[0].type == SeqEvent::NoteOff);
        out.clear();
        seq.process(s, false, 0, sps, 512, out);   // stopped
        CHECK(out.empty() && !seq.anySounding());
    }

    // ---- project files: the app's own project (made with the app's code: tests/make_app_project.mjs) ----
    if (argc > 1) {
        std::ifstream f(argv[1]);
        std::stringstream ss;
        ss << f.rdbuf();
        std::vector<std::string> warn;
        Song s = songFromJson(nlohmann::ordered_json::parse(ss.str()), &warn);
        for (auto& w : warn) std::printf("  import note: %s\n", w.c_str());
        CHECK(s.trackCount() == 5);
        CHECK(std::abs(s.bpm - 126) < 1e-9 && s.songMode && s.order == std::vector<int>({0, 1, 1}));
        CHECK(s.patterns.size() == 2 && s.patterns[0].length == 16 && s.patterns[1].length == 32);
        CHECK(s.tracks[0].own.engine == "juno106" && s.tracks[2].own.engine == "sawtooth" && s.tracks[3].own.engine == "kick");
        CHECK(s.tracks[1].midiChannel == 5 && s.tracks[4].defaultInst == 2);
        CHECK(s.bank[0].engine == "subbass" && s.bank[1].engine == "maxsynth" && !s.bank[30].valid());
        const auto& c = s.patterns[0].at(0, 0);
        CHECK(c.note == 60 && c.vol == 100 && c.chordN == 3 && c.chord[1] == 3 && c.chordSym == "Cm");
        CHECK(s.patterns[0].at(0, 8).note == kNoteOff);
        CHECK(s.patterns[0].at(1, 0).inst == 1 && s.patterns[0].at(1, 0).fx("RT") == 0);
        CHECK(s.patterns[0].at(1, 4).fx("GL") == 1 && s.patterns[0].at(1, 4).fx("SD") == 64);
        CHECK(s.patterns[0].at(2, 2).pr == 0 && s.patterns[0].at(4, 12).cc1 == 74);
        CHECK(s.patterns[1].at(3, 0).drums[0] == 120 && s.patterns[1].at(3, 0).drums[7] == 80);
        // round trip: write → read → identical steps
        auto j = songToJson(s);
        Song back = songFromJson(nlohmann::ordered_json::parse(j.dump()));
        bool same = back.patterns.size() == s.patterns.size();
        for (size_t p = 0; same && p < s.patterns.size(); ++p)
            for (int t = 0; same && t < s.trackCount(); ++t)
                for (int k = 0; same && k < s.patterns[p].length; ++k) {
                    const auto &a = s.patterns[p].at(t, k), &b = back.patterns[p].at(t, k);
                    same = a.note == b.note && a.inst == b.inst && a.vol == b.vol && a.pr == b.pr && a.cc1 == b.cc1 && a.ccv1 == b.ccv1 &&
                           std::string(a.fx1) == b.fx1 && std::string(a.fx2) == b.fx2 && a.fv1 == b.fv1 && a.fv2 == b.fv2 &&
                           a.chordN == b.chordN && a.drums == b.drums;
                }
        CHECK(same);
        CHECK(back.tracks[0].extra.contains("fx") && back.extra.contains("theme"));  // the app's other settings survive
        CHECK(back.bank[0].patch == s.bank[0].patch);
        // it plays
        auto on = filter(run(s, 1.0, 126), SeqEvent::NoteOn);
        CHECK(on.size() >= 6);
        // every needed instrument builds
        auto rack = Rack::build(s, 48000, 512, nullptr);
        CHECK(rack->get(0, -1) && rack->get(1, 0) && rack->get(4, 1) && rack->get(3, -1));
        CHECK(!rack->needsRebuild(s));
        s.tracks[0].own.engine = "dx7";
        CHECK(rack->needsRebuild(s));
        auto rack2 = Rack::build(s, 48000, 512, rack.get());
        CHECK(rack2->strips[1].adopt[1]);  // slot 1 on track 2 unchanged → reused
        rack2->adopt(*rack, s);
        CHECK(rack2->get(1, 0) && !rack->get(1, 0) && rack2->get(0, -1)->identity() == "engine:dx7");
    } else {
        std::printf("  (no app project given: project-file checks skipped)\n");
    }

    // ---- every engine plays every 10th preset; the plain voices and a sample play ----
    {
        int engines = 0, presetsPlayed = 0, silent = 0, broken = 0;
        for (const auto& b : presetBanks()) {
            const auto* spec = maxdesk::synth::engine(b.kind);
            CHECK(spec != nullptr);
            if (!spec) continue;
            ++engines;
            const bool drum = std::string(b.kind) == "rd9" || std::string(b.kind) == "tr8" || std::string(b.kind) == "mc303" ||
                              std::string(b.kind) == "tr808";
            for (int i = 0; i < b.count; i += 10) {
                Sound snd;
                snd.engine = b.kind;
                auto patch = maxdesk::synth::defaults(*spec);
                for (int k = 0; k < b.params && k < int(patch.size()); ++k) patch[size_t(k)] = b.values[size_t(i) * size_t(b.params) + size_t(k)];
                snd.patch = maxdesk::synth::patchToJson(*spec, patch);
                auto ins = makeInstrument(snd);
                // the vocoder needs a modulator; it is checked for NaN only
                const float pk = renderPeak(*ins, drum ? 36 : 60, 100.f / 255.f);
                ++presetsPlayed;
                if (pk < 0) ++broken;
                else if (pk < 1e-4f && std::string(b.kind) != "vocoder") {
                    ++silent;
                    std::printf("  silent: %s preset %d %s\n", b.kind, i, b.names[i]);
                }
            }
        }
        std::printf("  engines %d, presets played %d, silent %d, broken %d\n", engines, presetsPlayed, silent, broken);
        CHECK(engines == 36);
        CHECK(broken == 0);
        CHECK(silent <= presetsPlayed / 50);  // a few presets are pads with slow attacks or need held notes
        for (const char* k : {"square", "sawtooth", "triangle", "sine", "fm", "noise", "kick"}) {
            Sound snd;
            snd.engine = k;
            snd.patch = {{"modRatio", 2}, {"modIndex", 100}};
            auto ins = makeInstrument(snd);
            const float pk = renderPeak(*ins, 60, 64.f / 255.f);
            CHECK(pk > 0.05f && pk < 1.0f);
        }
        Sound smp;
        smp.engine = "sample";
        auto sd = std::make_shared<SampleData>();
        sd->rate = 44100;
        sd->ch.assign(1, std::vector<float>(44100, 0.5f));
        smp.sample = sd;
        auto ins = makeInstrument(smp);
        CHECK(renderPeak(*ins, 72, 0.5f) > 0.1f);
    }

    // ---- automation lanes ----
    {
        Song s = Song::blank(2, 16);
        CHECK(s.addAutoLane(0, "cutoff") == 0);
        CHECK(s.addAutoLane(0, "reso") == 1);
        CHECK(s.addAutoLane(0, "cutoff") == 0);  // already there
        s.patterns[0].at(0, 0).au[0] = 10;
        s.patterns[0].at(0, 0).note = 60;
        s.patterns[0].at(0, 4).au[1] = 127;
        CHECK(!s.patterns[0].at(0, 4).empty());
        // the lane's event comes before the note on the same step, and carries the value
        auto ev = run(s, 0.6);
        CHECK(!ev.empty() && ev[0].e.type == SeqEvent::Param && ev[0].e.note == 0 && ev[0].e.velocity == 10 && ev[0].time == 0);
        CHECK(ev.size() >= 2 && ev[1].e.type == SeqEvent::NoteOn);
        auto pv = filter(ev, SeqEvent::Param);
        CHECK(pv.size() == 2 && pv[1].e.note == 1 && pv[1].e.velocity == 127 && pv[1].time == 4 * 6000 && pv[1].e.slot == -1);
        // round trip through the project file
        Song b = songFromJson(songToJson(s));
        CHECK(b.tracks[0].autoParams.size() == 2 && b.tracks[0].autoParams[0] == "cutoff" && b.tracks[0].autoParams[1] == "reso");
        CHECK(b.patterns[0].at(0, 0).au[0] == 10 && b.patterns[0].at(0, 4).au[1] == 127 && b.patterns[0].at(0, 1).au[0] == -1);
        // the app sees them on its macro lanes too (MAX SYNTH: macro1 = cutoff, macro2 = reso)
        const auto j = songToJson(s);
        CHECK(j["patterns"][0]["tracks"][0][0]["macro1"] == 10);
        CHECK(j["patterns"][0]["tracks"][0][4]["macro2"] == 127);
        // removing a lane moves the later ones up
        s.removeAutoLane(0, 0);
        CHECK(s.tracks[0].autoParams.size() == 1 && s.tracks[0].autoParams[0] == "reso");
        CHECK(s.patterns[0].at(0, 4).au[0] == 127 && s.patterns[0].at(0, 0).au[0] == -1);
        // at most 32
        Song c = Song::blank(1, 16);
        int last = 0;
        for (int i = 0; i < 33; ++i) last = c.addAutoLane(0, "p" + std::to_string(i));
        CHECK(last == -1 && c.tracks[0].autoParams.size() == 32);
        // lane 32 holds and round-trips its values
        c.patterns[0].at(0, 3).au[31] = 77;
        Song cr = songFromJson(songToJson(c));
        CHECK(cr.tracks[0].autoParams.size() == 32 && cr.patterns[0].at(0, 3).au[31] == 77 && cr.patterns[0].at(0, 3).au[30] == -1);
    }
    {
        // a project from the web app: macro lanes land on the parameters they drive there
        nlohmann::ordered_json st = {{"note", "C-4"}, {"macro1", 33}, {"macro9", 99}};
        nlohmann::ordered_json j = {{"format", "maxtracker-project"}, {"version", 2}, {"bpm", 120},
                                    {"patterns", {{{"tracks", {{st}}}}}}, {"song", {0}},
                                    {"tracks", {{{"name", "A"}, {"engine", "maxsynth"}, {"synth", nlohmann::ordered_json::object()}}}}};
        Song s = songFromJson(j);
        CHECK(appMacroParam("maxsynth", 0) == "cutoff");
        CHECK(appMacroLane("maxsynth", "reso") == 1);
        CHECK(s.tracks[0].autoParams.size() == 2);
        if (s.tracks[0].autoParams.size() == 2) {
            CHECK(s.tracks[0].autoParams[0] == "cutoff" && s.patterns[0].at(0, 0).au[0] == 33);
            CHECK(s.tracks[0].autoParams[1] == appMacroParam("maxsynth", 8) && s.patterns[0].at(0, 0).au[1] == 99);
        }
    }
    {
        // FL / RS commands move the sound's cutoff / resonance on the step's sound
        Song s = Song::blank(1, 16);
        auto& st = s.patterns[0].at(0, 2);
        st.fx1[0] = 'F'; st.fx1[1] = 'L'; st.fv1 = 64;
        st.fx2[0] = 'R'; st.fx2[1] = 'S'; st.fv2 = 5;
        auto pv = filter(run(s, 0.4), SeqEvent::Param);
        CHECK(pv.size() == 2 && pv[0].e.note == SeqEvent::kParamCutoff && pv[0].e.velocity == 64 && pv[0].time == 2 * 6000);
        CHECK(pv.size() == 2 && pv[1].e.note == SeqEvent::kParamReso && pv[1].e.velocity == 5);
        // and an engine takes a parameter by id
        Sound snd;
        snd.engine = "maxsynth";
        snd.patch = nlohmann::ordered_json::object();
        auto ins = makeInstrument(snd);
        CHECK(ins && ins->setParamNorm("cutoff", 0.25));
        CHECK(ins && !ins->setParamNorm("noSuchParam", 0.25));
        if (auto* e = dynamic_cast<EngineInstrument*>(ins.get())) {
            const auto& sp = e->engine().spec();
            const int i = sp.index("cutoff");
            CHECK(i >= 0 && std::abs(maxdesk::synth::toNorm(sp.params[size_t(i)], e->engine().param(i)) - 0.25) < 1e-6);
        }
    }

    {
        // 1.3: the lane tools from the web app's lane headers
        namespace L = mt::lanes;
        Song s = Song::blank(1, 16);
        auto& p = s.patterns[0];
        L::ramp(p, 0, L::Vol, 0, 127, L::Curve::Linear);
        CHECK(p.at(0, 0).vol == 0 && p.at(0, 15).vol == 127 && p.at(0, 5).vol == 42);
        L::ramp(p, 0, L::autoLane(3), 0, 100, L::Curve::Exp);
        CHECK(p.at(0, 15).au[3] == 100 && p.at(0, 8).au[3] < 50);
        L::scale(p, 0, L::Vol, 0.5, 0);
        CHECK(p.at(0, 15).vol == 64);
        L::flip(p, 0, L::Vol);
        CHECK(p.at(0, 15).vol == 63 && p.at(0, 0).vol == 127);
        L::every(p, 0, L::autoLane(0), 4, 0, 99);
        CHECK(p.at(0, 0).au[0] == 99 && p.at(0, 1).au[0] == -1 && p.at(0, 4).au[0] == 99);
        L::rotate(p, 0, L::autoLane(0), 1);
        CHECK(p.at(0, 1).au[0] == 99 && p.at(0, 0).au[0] == -1);
        L::fxCommand(p, 0, 2, "RT");
        CHECK(std::string(p.at(0, 7).fx3) == "RT");
        L::clear(p, 0, L::fxLane(2));
        CHECK(p.at(0, 7).fx3[0] == 0);
        // notes
        p.at(0, 0).note = 60; p.at(0, 4).note = 64; p.at(0, 8).note = 67;
        L::invertNotes(p, 0);  // pivot 64: 60 → 68, 64 → 64, 67 → 61
        CHECK(p.at(0, 0).note == 68 && p.at(0, 4).note == 64 && p.at(0, 8).note == 61);
        L::reverseNotes(p, 0);
        CHECK(p.at(0, 0).note == 61 && p.at(0, 8).note == 68);
        L::shiftNotes(p, 0, 1);
        CHECK(p.at(0, 1).note == 61 && p.at(0, 0).note == kNoteEmpty);
        L::addNoteOffs(p, 0);
        CHECK(p.at(0, 2).note == kNoteOff);
        L::clearNoteOffs(p, 0);
        CHECK(p.at(0, 2).note == kNoteEmpty);
        L::doubleNotes(p, 0);
        CHECK(p.at(0, 2).note == 61);
        L::snap(p, 0, 0, L::scales()[0].mask);  // C major: 61 → 60, 64 stays, 68 → 67
        CHECK(p.at(0, 1).note == 60 && p.at(0, 5).note == 64 && p.at(0, 9).note == 67);
        CHECK(L::snapToScale(66, 0, L::scales()[0].mask) == 65);  // F# → F (ties go down)
        L::velocity(p, 0, 80);
        CHECK(p.at(0, 1).vol == 80 && p.at(0, 3).vol != 80);
        L::transpose(p, 0, 12);
        CHECK(p.at(0, 1).note == 72);
    }
    {
        // FX3 / FX4: saved, read back, and played (RT on FX3 retriggers)
        Song s = Song::blank(1, 16);
        s.patterns[0].at(0, 0).note = 60;
        std::snprintf(s.patterns[0].at(0, 0).fx3, 3, "RT");
        s.patterns[0].at(0, 0).fv3 = 0;
        std::snprintf(s.patterns[0].at(0, 2).fx4, 3, "FL");
        s.patterns[0].at(0, 2).fv4 = 99;
        Song b = songFromJson(songToJson(s));
        CHECK(std::string(b.patterns[0].at(0, 0).fx3) == "RT" && b.patterns[0].at(0, 0).fv3 == 0);
        CHECK(std::string(b.patterns[0].at(0, 2).fx4) == "FL" && b.patterns[0].at(0, 2).fv4 == 99);
        CHECK(b.patterns[0].at(0, 0).fx("RT") == 0 && b.patterns[0].at(0, 2).fx("FL") == 99);
        CHECK(!songToJson(Song::blank(1, 16))["patterns"][0]["tracks"][0][0].contains("fx3"));  // only when used
    }
    {
        // the CONTROLLER matrix: the MAX49 layout, saved with the song, found by message
        Song s = Song::blank(2, 16);
        CHECK(s.controller.controls.size() == 32 && s.controller.controls[0].name == "FADER 1" && s.controller.controls[24].name == "PAD 1");
        CHECK(s.controller.controls[16].mode == CtlControl::Toggle && s.controller.controls[24].mode == CtlControl::Velocity);
        auto& f1 = s.controller.controls[0];
        f1.msg = CtlControl::CC; f1.number = 20; f1.channel = 1;
        f1.targets.push_back({0, "cutoff", 0.f, 1.f});
        f1.targets.push_back({1, "ext:2", 0.25f, 0.75f});
        auto& pad = s.controller.controls[24];
        pad.msg = CtlControl::Note; pad.number = 36; pad.channel = 0;
        CHECK(s.controller.find(0xB0, 20) == 0 && s.controller.find(0xB1, 20) == -1 && s.controller.find(0x99, 36) == 24 && s.controller.find(0xB0, 21) == -1);
        Song b = songFromJson(songToJson(s));
        CHECK(b.controller.controls.size() == 32 && b.controller.controls[0].targets.size() == 2);
        CHECK(b.controller.controls[0].targets[1].track == 1 && b.controller.controls[0].targets[1].param == "ext:2" &&
              std::abs(b.controller.controls[0].targets[1].lo - 0.25f) < 1e-6);
        CHECK(b.controller.find(0xB0, 20) == 0 && b.controller.find(0x90, 36) == 24);
    }
    {
        // a plug-in's real parameters: the bridge service sends them; picking one gives it a CC and a lane
        Song s = Song::externalLayout(1, 16);
        auto r = applyBridgeCommand(s, nlohmann::ordered_json::parse(R"({"cmd":"layout","layout":"single","tracks":1})"));
        CHECK(r.ok && s.single());
        r = applyBridgeCommand(s, nlohmann::ordered_json::parse(R"J({"cmd":"fxCatalog","tracks":[{"track":1,"fx":[
            {"name":"VST3i: Serum 2 (Xfer)","guid":"{AAA}","where":"BASS","params":[[0,"Master Vol"],[5,"Filter Cutoff"],[6,"Filter Res"]]},
            {"name":"VST3: ValhallaRoom","guid":"{BBB}","where":"BASS","params":[[0,"Mix"],[1,"Decay"]]}]}]})J"));
        CHECK(r.ok && s.tracks[0].ext.reach.size() == 2 && s.tracks[0].ext.reach[0].params.size() == 3);
        auto& ext = s.tracks[0].ext;
        const int a = ext.paramFor(ext.reach[0], 5, "Filter Cutoff");
        const int b2 = ext.paramFor(ext.reach[1], 1, "Decay");
        CHECK(a >= 0 && b2 == a + 1 && ext.params[size_t(a)].fxGuid == "{AAA}" && ext.params[size_t(b2)].fxGuid == "{BBB}");
        CHECK(ext.params[size_t(a)].number != ext.params[size_t(b2)].number && ext.paramFor(ext.reach[0], 5, "x") == a);
        CHECK(s.addAutoLane(0, extParamId(b2)) == 0 && s.laneLabel(0, 0) == "Decay");
        // the catalogue and the picked parameters survive a save; the state file says what's linked to what
        Song c = songFromJson(songToJson(s));
        CHECK(c.single() && c.tracks[0].ext.reach.size() == 2 && c.tracks[0].ext.reach[1].params[1].second == "Decay");
        CHECK(c.tracks[0].ext.params[size_t(b2)].fxGuid == "{BBB}" && c.tracks[0].ext.params[size_t(b2)].fxParam == 1);
        BridgeInfo info;
        info.wantCatalog = true;
        auto st = bridgeState(c, info);
        CHECK(st["layout"] == "single" && st["wantCatalog"] == true && st["tracks"][0]["external"]["params"][size_t(b2)]["fxGuid"] == "{BBB}");
        // a new layout keeps the controller matrix (it belongs to the rig)
        c.controller.controls[0].number = 7;
        applyBridgeCommand(c, nlohmann::ordered_json::parse(R"({"cmd":"layout","layout":"multi","tracks":4})"));
        CHECK(c.trackCount() == 4 && !c.single() && c.controller.controls[0].number == 7);
    }

    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
