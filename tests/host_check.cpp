// Loads the built MAX Tracker VST3 the way a DAW does and checks it:
//   MIDI OUT mode prints the patterns as MIDI on each track's channel, on the host's beat grid, at the host's tempo;
//   SYNTHS mode makes sound and no notes; host loops and stops release every note; MIDI thru; live play;
//   the state (the whole song) survives save / restore; the editor opens (screenshot).
//   max_host_check <MAX Tracker.vst3> <app_project.json> [screenshot.png]
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <cstdio>
#include <map>

static int failures = 0, checks = 0;
#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        ++checks;                                                              \
        if (!(cond)) {                                                         \
            ++failures;                                                        \
            std::printf("FAIL line %d: %s  ", __LINE__, #cond);                \
            std::printf(__VA_ARGS__);                                          \
            std::printf("\n");                                                 \
        }                                                                      \
    } while (0)

struct TestHead : juce::AudioPlayHead {
    bool playing = true;
    double bpm = 120, ppq = 0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo p;
        p.setIsPlaying(playing);
        p.setBpm(bpm);
        p.setPpqPosition(ppq);
        p.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
        return p;
    }
};

struct Out {
    struct Ev { long long t; juce::MidiMessage m; };
    std::vector<Ev> midi;
    double peak = 0, sumSq = 0;
    long long frames = 0;
};

static juce::AudioProcessorParameter* param(juce::AudioPluginInstance& p, const juce::String& name) {
    for (auto* x : p.getParameters())
        if (x->getName(64).equalsIgnoreCase(name)) return x;
    return nullptr;
}

// Runs `seconds` of blocks, advancing the head while it plays. `input` = MIDI fed in at absolute sample times.
static Out run(juce::AudioPluginInstance& p, TestHead& head, double seconds, double sr, int block, long long startAt = 0,
               std::vector<std::pair<long long, juce::MidiMessage>> input = {}) {
    Out o;
    juce::AudioBuffer<float> buf(p.getTotalNumOutputChannels(), block);
    juce::MidiBuffer mb;
    const long long total = (long long)(seconds * sr);
    for (long long t = 0; t < total; t += block) {
        buf.clear();
        mb.clear();
        for (auto& [at, m] : input)
            if (at >= t && at < t + block) mb.addEvent(m, int(at - t));
        p.processBlock(buf, mb);
        for (const auto meta : mb) o.midi.push_back({startAt + t + meta.samplePosition, meta.getMessage()});
        for (int c = 0; c < juce::jmin(2, buf.getNumChannels()); ++c)
            for (int k = 0; k < block; ++k) {
                const double v = buf.getSample(c, k);
                o.peak = std::max(o.peak, std::abs(v));
                o.sumSq += v * v;
            }
        o.frames += block;
        if (head.playing) head.ppq += head.bpm / 60.0 * block / sr;
    }
    return o;
}

static juce::MemoryBlock stateFor(const juce::String& json, int mode) {
    juce::MemoryOutputStream packed;
    {
        juce::GZIPCompressorOutputStream gz(packed, 6);
        gz.write(json.toRawUTF8(), json.getNumBytesAsUTF8());
    }
    juce::XmlElement x("MAXTRACKER");
    x.setAttribute("version", 1);
    x.setAttribute("mode", mode);
    x.setAttribute("followHost", 1);
    x.setAttribute("songMode", 1);
    x.setAttribute("pattern", 1);
    x.setAttribute("master", 0.0);
    x.setAttribute("midiThru", 1);
    x.createNewChildElement("SONG")->addTextElement(packed.getMemoryBlock().toBase64Encoding());
    juce::MemoryBlock raw;
    juce::AudioProcessor::copyXmlToBinary(x, raw);
    // a hosted VST3's state is the component's state wrapped by JUCE's VST3 host
    juce::XmlElement w("VST3PluginState");
    w.createNewChildElement("IComponent")->addTextElement(raw.toBase64Encoding());
    juce::MemoryBlock mb;
    juce::AudioProcessor::copyXmlToBinary(w, mb);
    return mb;
}

// the plugin's own state inside a hosted VST3's state
static std::unique_ptr<juce::XmlElement> pluginState(const juce::MemoryBlock& hosted) {
    auto w = juce::AudioProcessor::getXmlFromBinary(hosted.getData(), int(hosted.getSize()));
    if (!w || !w->getChildByName("IComponent")) return nullptr;
    juce::MemoryBlock raw;
    raw.fromBase64Encoding(w->getChildByName("IComponent")->getAllSubText());
    return juce::AudioProcessor::getXmlFromBinary(raw.getData(), int(raw.getSize()));
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 3) {
        std::printf("usage: max_host_check <plugin.vst3> <app_project.json> [shot.png]\n");
        return 2;
    }
    const juce::File pluginFile(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
    const juce::String projectJson = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]).loadFileAsString();

    juce::AudioPluginFormatManager fm;
    fm.addFormat(new juce::VST3PluginFormat());
    juce::OwnedArray<juce::PluginDescription> types;
    for (auto* f : fm.getFormats()) f->findAllTypesForFile(types, pluginFile.getFullPathName());
    if (types.isEmpty()) {
        std::printf("FAIL: no plugin found in %s\n", pluginFile.getFullPathName().toRawUTF8());
        return 1;
    }
    const auto desc = *types[0];
    std::printf("Loaded %s (%s) by %s, instrument=%d\n", desc.name.toRawUTF8(), desc.pluginFormatName.toRawUTF8(),
                desc.manufacturerName.toRawUTF8(), int(desc.isInstrument));
    const double sr = 48000;
    const int block = 480;
    juce::String err;
    auto plug = fm.createPluginInstance(desc, sr, block, err);
    CHECK(plug != nullptr, "%s", err.toRawUTF8());
    if (!plug) return 1;
    CHECK(plug->producesMidi() && plug->acceptsMidi(), "MIDI in %d out %d", int(plug->acceptsMidi()), int(plug->producesMidi()));
    TestHead head;
    plug->setPlayHead(&head);
    plug->enableAllBuses();
    plug->setRateAndBufferSizeDetails(sr, block);
    plug->prepareToPlay(sr, block);

    // the app's project: 126 BPM in the file, song mode, order 0 1 1; track 2 on MIDI channel 5
    const auto st0 = stateFor(projectJson, 1);
    plug->setStateInformation(st0.getData(), int(st0.getSize()));
    auto* mode = param(*plug, "MODE");
    CHECK(mode != nullptr, "no MODE parameter");
    CHECK(param(*plug, "PATTERN") && param(*plug, "SONG MODE") && param(*plug, "FOLLOW HOST"), "parameters");
    if (mode) CHECK(juce::roundToInt(mode->getValue() * 2) == 1, "mode after state = %f", mode->getValue());

    // ---- MIDI OUT at 120 BPM (the host's tempo wins over the file's 126) ----
    head.playing = true; head.ppq = 0; head.bpm = 120;
    auto o = run(*plug, head, 4.2, sr, block);  // the song is 16 + 32 + 32 steps
    std::map<int, int> onsByCh;
    std::vector<Out::Ev> ons;
    for (auto& e : o.midi)
        if (e.m.isNoteOn()) { ons.push_back(e); onsByCh[e.m.getChannel()]++; }
    std::printf("MIDI OUT: %zu note-ons, %zu events, peak audio %.6f\n", ons.size(), o.midi.size(), o.peak);
    CHECK(!ons.empty(), "no notes");
    CHECK(o.peak < 1e-6, "audio in MIDI OUT mode: %f", o.peak);
    // pattern 1 step 0: track 1 plays a C minor chord (C-4 + 3 + 7) on channel 1; track 2's C-2 (RT: 2 hits) on ch 5
    int chordAt0 = 0, ch5At0 = 0;
    for (auto& e : ons) {
        if (e.t == 0 && e.m.getChannel() == 1 && (e.m.getNoteNumber() == 60 || e.m.getNoteNumber() == 63 || e.m.getNoteNumber() == 67)) ++chordAt0;
        if (e.m.getChannel() == 5 && e.m.getNoteNumber() == 36 && (e.t == 0 || e.t == 3000)) ++ch5At0;
    }
    CHECK(chordAt0 == 3, "chord notes at 0: %d", chordAt0);
    CHECK(ch5At0 == 2, "track 2 retrigger on channel 5: %d", ch5At0);
    // every note lands on the 16th grid (6000 samples) or a known offset (RT half step, SD 64 → +0.4535 step)
    const auto sd64 = [](double stepLen) { return (long long)std::floor(64.0 / 127.0 * 0.9 * stepLen + 1e-6); };
    int offGrid = 0;
    for (auto& e : ons) {
        const long long m = e.t % 3000;
        if (m != 0 && (e.t % 6000) != sd64(6000)) { ++offGrid; std::printf("  off grid: t=%lld ch=%d n=%d\n", e.t, e.m.getChannel(), e.m.getNoteNumber()); }
    }
    CHECK(offGrid == 0, "%d notes off the grid", offGrid);
    // pattern 2 (song position 16 steps = 96000) track 4 drum lanes: BD 36 vel 120 + CH 42 vel 80, channel 4
    int drums = 0;
    for (auto& e : ons)
        if (e.t == 96000 && e.m.getChannel() == 4 && ((e.m.getNoteNumber() == 36 && e.m.getVelocity() == 120) || (e.m.getNoteNumber() == 42 && e.m.getVelocity() == 80))) ++drums;
    CHECK(drums == 2, "drum lane notes at bar 2: %d", drums);

    // ---- stop: every note released ----
    head.playing = false;
    auto stop = run(*plug, head, 0.1, sr, block, o.frames);
    std::map<std::pair<int, int>, int> held;
    for (auto* v : {&o, &stop})
        for (auto& e : v->midi) {
            if (e.m.isNoteOn()) held[{e.m.getChannel(), e.m.getNoteNumber()}]++;
            else if (e.m.isNoteOff()) held[{e.m.getChannel(), e.m.getNoteNumber()}]--;
        }
    int hanging = 0;
    for (auto& [k, v] : held) if (v > 0) hanging += v;
    CHECK(hanging == 0, "%d notes left hanging after stop", hanging);

    // ---- tempo: 90 BPM → a step is 8000 samples; host loop back to the start releases notes ----
    head.playing = true; head.ppq = 0; head.bpm = 90;
    auto slow = run(*plug, head, 1.2, sr, block);
    std::vector<long long> t1;
    for (auto& e : slow.midi)
        if (e.m.isNoteOn() && e.m.getChannel() == 1) t1.push_back(e.t);
    CHECK(!t1.empty() && t1.front() == 0, "first note at 0");
    bool sawStep = false;
    for (auto& e : slow.midi)
        if (e.m.isNoteOn() && e.m.getChannel() == 3 && e.t == 2 * 8000) sawStep = true;  // track 3: G-5 on step 2 (PR 0 → never!)
    CHECK(!sawStep, "a PR 0 step played");
    bool sawCh5 = false;
    for (auto& e : slow.midi)
        if (e.m.isNoteOn() && e.m.getChannel() == 5 && e.t == 4 * 8000 + sd64(8000)) sawCh5 = true;  // step 4, SD 64
    CHECK(sawCh5, "SD-shifted note at 90 BPM");
    head.ppq = 0;  // loop
    auto loop = run(*plug, head, 0.05, sr, block);
    int offsAtLoop = 0;
    for (auto& e : loop.midi) if (e.m.isNoteOff() && e.t == 0) ++offsAtLoop;
    std::printf("loop: %d note-offs at the jump\n", offsAtLoop);
    head.playing = false;
    run(*plug, head, 0.05, sr, block);

    // ---- MIDI thru ----
    {
        head.playing = false;
        auto th = run(*plug, head, 0.05, sr, block, 0, {{100, juce::MidiMessage::noteOn(7, 64, juce::uint8(90))}, {900, juce::MidiMessage::noteOff(7, 64)}});
        int thru = 0;
        for (auto& e : th.midi) if ((e.m.isNoteOn() || e.m.isNoteOff()) && e.m.getChannel() == 7 && e.m.getNoteNumber() == 64) ++thru;
        CHECK(thru == 2, "MIDI thru passed %d of 2", thru);
    }

    // ---- SYNTHS: sound, no notes out ----
    if (mode) mode->setValueNotifyingHost(0.f);
    run(*plug, head, 0.02, sr, block);  // the mode change releases what sounds
    head.playing = true; head.ppq = 0; head.bpm = 120;
    auto syn = run(*plug, head, 2.0, sr, block);
    int synthNotes = 0;
    for (auto& e : syn.midi) if (e.m.isNoteOn()) ++synthNotes;
    const double rms = std::sqrt(syn.sumSq / double(std::max<long long>(1, syn.frames * 2)));
    std::printf("SYNTHS: peak %.3f, rms %.4f (%.1f dBFS), note-ons out %d\n", syn.peak, rms, juce::Decibels::gainToDecibels(rms), synthNotes);
    CHECK(syn.peak > 0.01 && std::isfinite(syn.peak), "no sound in SYNTHS mode (peak %f)", syn.peak);
    CHECK(synthNotes == 0, "SYNTHS mode sent %d notes", synthNotes);
    head.playing = false;
    run(*plug, head, 0.5, sr, block);

    // ---- live play: a note on the MIDI input plays the selected track's sound ----
    {
        auto live = run(*plug, head, 0.5, sr, block, 0, {{0, juce::MidiMessage::noteOn(1, 60, juce::uint8(110))}, {12000, juce::MidiMessage::noteOff(1, 60)}});
        std::printf("live play: peak %.3f\n", live.peak);
        CHECK(live.peak > 0.005, "live MIDI note made no sound (peak %f)", live.peak);
    }

    // ---- BOTH ----
    if (mode) mode->setValueNotifyingHost(1.f);
    head.playing = true; head.ppq = 0;
    auto both = run(*plug, head, 1.0, sr, block);
    int bothNotes = 0;
    for (auto& e : both.midi) if (e.m.isNoteOn()) ++bothNotes;
    CHECK(bothNotes > 0 && both.peak > 0.01, "SYNTHS + MIDI: %d notes, peak %f", bothNotes, both.peak);
    head.playing = false;
    run(*plug, head, 0.1, sr, block);

    // ---- state round trip ----
    {
        juce::MemoryBlock st;
        plug->getStateInformation(st);
        auto plug2 = fm.createPluginInstance(desc, sr, block, err);
        plug2->setStateInformation(st.getData(), int(st.getSize()));
        juce::MemoryBlock st2;
        plug2->getStateInformation(st2);
        auto x1 = pluginState(st);
        auto x2 = pluginState(st2);
        CHECK(x1 && x2 && x1->getChildByName("SONG") && x2->getChildByName("SONG"), "plugin state not found");
        auto unpack = [](juce::XmlElement* x) {
            if (!x || !x->getChildByName("SONG")) return juce::String();
            juce::MemoryBlock packed;
            packed.fromBase64Encoding(x->getChildByName("SONG")->getAllSubText().trim());
            juce::MemoryInputStream mis(packed, false);
            juce::GZIPDecompressorInputStream gz(mis);
            return gz.readEntireStreamAsString();
        };
        CHECK(x1 && x2 && unpack(x1.get()) == unpack(x2.get()), "song changed through save / restore");
        CHECK(x1 && x2 && x1->getIntAttribute("mode") == x2->getIntAttribute("mode"), "mode changed through save / restore");
        std::printf("state: %zu bytes\n", size_t(st.getSize()));
    }

    // ---- automation lanes: host parameters and pattern lanes ----
    {
        std::printf("parameters: %d\n", plug->getParameters().size());
        CHECK(plug->getParameters().size() >= 6 + 128, "automation lane parameters missing (%d)", plug->getParameters().size());
        // one MAX SYNTH track (no filter envelope) holding a long note, lane A1 = cutoff
        auto project = [](const juce::String& autoField) {
            return juce::String(R"({"format":"maxtracker-project","version":2,"bpm":120,"playMode":"pattern",)"
                                R"("patterns":[{"tracks":[[{"note":"C-3")") + autoField + R"(}]]}],"song":[0],)"
                   R"("tracks":[{"name":"A","engine":"maxsynth","synth":{"fEnvAmt":0},"plugin":{"hold":true,"autoLanes":["cutoff"]}}]})";
        };
        auto st = stateFor(project(""), 0);
        plug->setStateInformation(st.getData(), int(st.getSize()));
        for (int i = 0; i < 5; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        juce::AudioProcessorParameter* a1 = nullptr;
        for (auto* x : plug->getParameters())
            if (x->getName(64).startsWithIgnoreCase("T01 A1 ")) { a1 = x; break; }
        CHECK(a1 != nullptr, "no T01 A1 parameter");
        if (a1) {
            std::printf("lane parameter name: \"%s\"\n", a1->getName(64).toRawUTF8());
            CHECK(a1->getName(64).containsIgnoreCase("CUTOFF"), "T01 A1 is not named after its parameter: %s", a1->getName(64).toRawUTF8());
            auto level = [&](float v) {
                a1->setValueNotifyingHost(v);
                head.playing = true; head.ppq = 0;
                run(*plug, head, 0.25, sr, block);
                auto o = run(*plug, head, 0.25, sr, block);  // the sustained note
                head.playing = false;
                run(*plug, head, 0.3, sr, block);
                return std::sqrt(o.sumSq / double(std::max<long long>(1, o.frames * 2)));
            };
            const double dark = level(0.05f), bright = level(1.f);
            std::printf("host automation of CUTOFF: rms %.4f at 0.05, %.4f at 1.0\n", dark, bright);
            CHECK(bright > dark * 1.5 && dark >= 0, "automating T01 A1 didn't change the sound (%f vs %f)", dark, bright);
        }
        // the pattern's lane value moves it the same way, and goes out as the parameter's CC in MIDI OUT mode
        auto lane = [&](int v, int modeIndex) {
            auto s2 = stateFor(project(R"(,"auto":[)" + juce::String(v) + "]"), modeIndex);
            plug->setStateInformation(s2.getData(), int(s2.getSize()));
            head.playing = true; head.ppq = 0;
            auto o = run(*plug, head, 0.5, sr, block);
            head.playing = false;
            run(*plug, head, 0.3, sr, block);
            return o;
        };
        auto lo = lane(5, 0), hi = lane(127, 0);
        const double rlo = std::sqrt(lo.sumSq / double(std::max<long long>(1, lo.frames * 2)));
        const double rhi = std::sqrt(hi.sumSq / double(std::max<long long>(1, hi.frames * 2)));
        std::printf("pattern lane CUTOFF: rms %.4f at 5, %.4f at 127\n", rlo, rhi);
        CHECK(rhi > rlo * 1.5, "the pattern's automation lane didn't change the sound (%f vs %f)", rlo, rhi);
        auto mo = lane(100, 1);
        int ccs = 0;
        for (auto& e : mo.midi)
            if (e.m.isController() && e.m.getControllerValue() == 100) ++ccs;
        std::printf("MIDI OUT: %d CC messages with the lane's value\n", ccs);
        CHECK(ccs >= 1, "the lane's value didn't go out as a CC in MIDI OUT mode");
    }

    // ---- 1.2: driving an external instrument (the plug-in after MAX Tracker) ----
    {
        // one external track on MIDI channel 3: notes on steps 0 and 4, program 8 (7), lane A1 = CC 20 with a ramp curve
        const juce::String ext = R"({"format":"maxtracker-project","version":2,"bpm":120,"playMode":"pattern",)"
            R"("patterns":[{"tracks":[[{"note":"C-4","vol":100},{},{},{},{"note":"G-4"},{},{},{},{},{},{},{},{},{},{},{}]],)"
            R"("plugin":{"curves":[{"track":0,"lane":0,"points":[[0,0],[16,1]]}]}}],"song":[0],)"
            R"("tracks":[{"name":"EXT","engine":"maxsynth","plugin":{"midiChannel":3,"autoLanes":["ext:0"],)"
            R"("external":{"enabled":true,"fxName":"Some Synth","program":7,"params":[{"name":"Cut","kind":"CC","number":20}]}}}]})";
        auto st = stateFor(ext, 0);  // MODE: SYNTHS: an external track sends MIDI anyway
        plug->setStateInformation(st.getData(), int(st.getSize()));
        for (int i = 0; i < 5; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        head.playing = true; head.ppq = 0; head.bpm = 120;
        auto o = run(*plug, head, 1.98, sr, block);
        head.playing = false;
        run(*plug, head, 0.2, sr, block);
        int ons = 0, onsCh3 = 0, pc = -1, ccs = 0, repeats = 0, lastCc = -1, ccDown = 0;
        long long pcAt = -1;
        for (auto& e : o.midi) {
            if (e.m.isNoteOn()) { ++ons; onsCh3 += e.m.getChannel() == 3; }
            if (e.m.isProgramChange() && e.m.getChannel() == 3) { pc = e.m.getProgramChangeNumber(); pcAt = e.t; }
            if (e.m.isController() && e.m.getControllerNumber() == 20 && e.m.getChannel() == 3) {
                ++ccs;
                if (e.m.getControllerValue() == lastCc) ++repeats;
                if (e.m.getControllerValue() < lastCc) ++ccDown;
                lastCc = e.m.getControllerValue();
            }
        }
        std::printf("external track in SYNTHS mode: %d notes (%d on ch 3), program %d at %lld, %d CC20 (last %d), peak %.6f\n", ons, onsCh3, pc, pcAt, ccs,
                    lastCc, o.peak);
        CHECK(ons == 2 && onsCh3 == 2, "external notes: %d (%d on channel 3)", ons, onsCh3);
        CHECK(pc == 7 && pcAt == 0, "program change %d at %lld", pc, pcAt);
        CHECK(ccs >= 100 && ccs <= 128 && repeats == 0 && ccDown == 0 && lastCc >= 124, "curve CCs: %d, %d repeats, %d down, last %d", ccs, repeats,
              ccDown, lastCc);
        CHECK(o.peak < 1e-6, "an external track made sound in the plugin: %f", o.peak);
        // live input goes to the external track's channel
        auto live = run(*plug, head, 0.05, sr, block, 0, {{0, juce::MidiMessage::noteOn(1, 64, (juce::uint8)90)}, {1000, juce::MidiMessage::noteOff(1, 64)}});
        int liveCh3 = 0;
        for (auto& e : live.midi)
            if (e.m.isNoteOnOrOff() && e.m.getChannel() == 3 && e.m.getNoteNumber() == 64) ++liveCh3;
        CHECK(liveCh3 == 2, "live notes forwarded to channel 3: %d of 2", liveCh3);
        juce::AudioProcessorParameter* a1 = nullptr;
        for (auto* x : plug->getParameters())
            if (x->getName(64).startsWithIgnoreCase("T01 A1 ")) a1 = x;
        CHECK(a1 && a1->getName(64) == "T01 A1 CUT", "lane name: %s", a1 ? a1->getName(64).toRawUTF8() : "-");
        // the lane's host parameter drives the external parameter too
        if (a1) {
            a1->setValueNotifyingHost(0.5f);
            auto h = run(*plug, head, 0.02, sr, block);
            int v = -1;
            for (auto& e : h.midi)
                if (e.m.isController() && e.m.getControllerNumber() == 20) v = e.m.getControllerValue();
            CHECK(v == 64, "T01 A1 at 0.5 sent CC20 = %d", v);
        }
    }

    // ---- 1.3: the CONTROLLER matrix (MAX49 → lanes on several tracks) and track 1's lanes 9-32 ----
    {
        // two external tracks (channels 3 and 4); FADER 1 = CC 7 moves A1 on both (the second at half range);
        // PAD 1 = note 36 moves track 2's A1 by velocity; track 1 has 10 lanes, A10 = CC 22
        const juce::String ctl = R"({"format":"maxtracker-project","version":2,"bpm":120,"playMode":"pattern",)"
            R"("patterns":[{"tracks":[[{},{},{},{}],[{},{},{},{}]]}],"song":[0],)"
            R"("tracks":[{"name":"A","engine":"maxsynth","plugin":{"midiChannel":3,"autoLanes":["ext:0","","","","","","","","","ext:1"],)"
            R"("external":{"enabled":true,"fxName":"Synth A","params":[{"name":"Cut","kind":"CC","number":20},{"name":"Res","kind":"CC","number":22}]}}},)"
            R"({"name":"B","engine":"maxsynth","plugin":{"midiChannel":4,"autoLanes":["ext:0"],)"
            R"("external":{"enabled":true,"fxName":"Synth B","params":[{"name":"Drive","kind":"CC","number":21}]}}}],)"
            R"("plugin":{"layout":"multi","controller":{"device":"Akai MAX49","absorb":true,"controls":[)"
            R"({"name":"FADER 1","kind":"FADER","msg":"CC","channel":1,"number":7,"mode":"ABSOLUTE","targets":[{"track":1,"param":"ext:0"},{"track":2,"param":"ext:0","lo":0,"hi":0.5}]},)"
            R"({"name":"PAD 1","kind":"PAD","msg":"NOTE","channel":0,"number":36,"mode":"VELOCITY","targets":[{"track":2,"param":"ext:0"}]}]}}})";
        auto st = stateFor(ctl, 1);
        plug->setStateInformation(st.getData(), int(st.getSize()));
        for (int i = 0; i < 5; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        if (auto* th = param(*plug, "MIDI THRU")) th->setValueNotifyingHost(1.f);
        head.playing = false;
        auto o = run(*plug, head, 0.05, sr, block, 0,
                     {{0, juce::MidiMessage::controllerEvent(1, 7, 100)}, {600, juce::MidiMessage::noteOn(10, 36, (juce::uint8)64)},
                      {900, juce::MidiMessage::noteOff(10, 36)}, {1200, juce::MidiMessage::controllerEvent(1, 8, 55)}});
        int cc20 = -1, cc21 = -1, cc21pad = -1, cc7 = 0, cc8 = 0, note36 = 0;
        for (auto& e : o.midi) {
            if (e.m.isController() && e.m.getControllerNumber() == 20 && e.m.getChannel() == 3) cc20 = e.m.getControllerValue();
            if (e.m.isController() && e.m.getControllerNumber() == 21 && e.m.getChannel() == 4) { if (e.t < 600) cc21 = e.m.getControllerValue(); else cc21pad = e.m.getControllerValue(); }
            if (e.m.isController() && e.m.getControllerNumber() == 7) ++cc7;
            if (e.m.isController() && e.m.getControllerNumber() == 8) ++cc8;
            if (e.m.isNoteOnOrOff() && e.m.getNoteNumber() == 36) ++note36;
        }
        std::printf("controller matrix: fader 100 → CC20 %d (ch 3), CC21 %d (ch 4, half range); pad 64 → CC21 %d; CC7 passed %d, pad notes passed %d, CC8 (unmapped) passed %d\n",
                    cc20, cc21, cc21pad, cc7, note36, cc8);
        CHECK(cc20 == 100, "fader 1 → track 1 A1: CC20 = %d", cc20);
        CHECK(cc21 == 50, "fader 1 → track 2 A1 at half range: CC21 = %d", cc21);
        CHECK(cc21pad == 64, "pad 1 velocity → track 2 A1: CC21 = %d", cc21pad);
        CHECK(cc7 == 0 && note36 == 0, "mapped messages were absorbed (CC7 %d, note 36 %d)", cc7, note36);
        CHECK(cc8 >= 1, "an unmapped CC still passes through (%d)", cc8);
        // the lanes' host parameters follow the controller (Reaper can record them)
        for (int i = 0; i < 10; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        if (auto* a1 = param(*plug, "T01 A1 CUT")) CHECK(std::abs(a1->getValue() - 100.f / 127.f) < 0.01f, "T01 A1 followed the fader: %f", a1->getValue());
        else CHECK(false, "no T01 A1 CUT");
        // lane 10 of track 1 has its own host parameter, which drives its CC
        auto* a10 = param(*plug, "T01 A10 RES");
        CHECK(a10 != nullptr, "no T01 A10 RES parameter");
        if (a10) {
            a10->setValueNotifyingHost(1.f);
            auto h = run(*plug, head, 0.02, sr, block);
            int v = -1;
            for (auto& e : h.midi)
                if (e.m.isController() && e.m.getControllerNumber() == 22) v = e.m.getControllerValue();
            CHECK(v == 127, "T01 A10 at 1.0 sent CC22 = %d", v);
        }
        // the matrix is saved with the song
        juce::MemoryBlock saved;
        plug->getStateInformation(saved);
        plug->setStateInformation(saved.getData(), int(saved.getSize()));
        auto o2 = run(*plug, head, 0.02, sr, block, 0, {{0, juce::MidiMessage::controllerEvent(1, 7, 127)}});
        int again = -1;
        for (auto& e : o2.midi)
            if (e.m.isController() && e.m.getControllerNumber() == 20) again = e.m.getControllerValue();
        CHECK(again == 127, "after save / restore the fader still drives CC20 (%d)", again);
    }

    // ---- 1.2: the bridge (Control Hub scripts) ----
    {
        juce::AudioProcessorParameter* idp = nullptr;
        for (auto* x : plug->getParameters())
            if (x->getName(64) == "BRIDGE ID") idp = x;
        CHECK(idp != nullptr, "no BRIDGE ID parameter");
        if (idp) {
            const auto id = idp->getText(idp->getValue(), 32);
            std::printf("bridge id: %s\n", id.toRawUTF8());
            CHECK(id.startsWith("MT-") && id.length() == 9, "bridge id text %s", id.toRawUTF8());
            CHECK(!idp->isAutomatable(), "BRIDGE ID is automatable");
#if JUCE_MAC
            const auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Application Support/MAX Tracker/Bridge");
#else
            const auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("MAX Tracker/Bridge");
#endif
            dir.createDirectory();
            const auto cmd = dir.getChildFile(id + ".cmd.json");
            cmd.replaceWithText(R"({"seq":77,"commands":[{"cmd":"layout","layout":"multi","tracks":4,"mode":"MIDI OUT"},)"
                                R"({"cmd":"track","track":2,"name":"BASS","external":{"fxName":"Bass synth","params":["Cutoff","Drive"]},"lanesForParams":true}]})");
            juce::var state;
            for (int i = 0; i < 60; ++i) {
                juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
                state = juce::JSON::parse(dir.getChildFile(id + ".json"));
                if (!cmd.existsAsFile() && int(state["lastCommand"]["seq"]) == 77) break;
            }
            CHECK(!cmd.existsAsFile(), "the command file wasn't picked up");
            CHECK(int(state["lastCommand"]["seq"]) == 77 && bool(state["lastCommand"]["ok"]), "state file: %s", juce::JSON::toString(state["lastCommand"]).toRawUTF8());
            CHECK(state["tracks"].size() == 4 && state["tracks"][1]["name"].toString() == "BASS" && int(state["tracks"][1]["midiChannel"]) == 2,
                  "tracks in the state file");
            CHECK(state["tracks"][1]["lanes"].size() == 2 && state["tracks"][1]["lanes"][0]["hostParam"].toString() == "T02 A1" &&
                      int(state["tracks"][1]["lanes"][0]["number"]) == 3,
                  "lanes in the state file: %s", juce::JSON::toString(state["tracks"][1]["lanes"]).toRawUTF8());
            if (auto* m = param(*plug, "MODE")) CHECK(juce::roundToInt(m->getValue() * 2) == 1, "MODE after the bridge: %f", m->getValue());
        }
    }

    // ---- editor ----
    if (argc > 3) {
        std::unique_ptr<juce::AudioProcessorEditor> ed(plug->createEditorIfNeeded());
        CHECK(ed != nullptr, "no editor");
        if (ed) {
            ed->setVisible(true);
            for (int i = 0; i < 20; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
            auto img = ed->createComponentSnapshot(ed->getLocalBounds());
            juce::File out(juce::File::getCurrentWorkingDirectory().getChildFile(argv[3]));
            out.deleteFile();
            juce::FileOutputStream fos(out);
            juce::PNGImageFormat png;
            CHECK(png.writeImageToStream(img, fos), "screenshot");
            std::printf("editor %dx%d → %s\n", ed->getWidth(), ed->getHeight(), out.getFullPathName().toRawUTF8());
            plug->editorBeingDeleted(ed.get());
        }
    }
    plug->releaseResources();
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
