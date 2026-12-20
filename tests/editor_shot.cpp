// Renders the plugin window to a PNG without a host:
//   max_editor_shot out.png [project.json | -] [width height] [scene]
// scene: "auto" (a curve in the AUTOMATION box), "external" (a 1-track tracker driving an external synth),
// "single" (1.3: the 1-track view with a plug-in's real parameters on 14 lanes and FX1-FX4) or "matrix" (1.3: the
// CONTROLLER matrix routing the MAX49 to lanes on 4 tracks).
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2) return 2;
    MaxTrackerProcessor p;
    p.prepareToPlay(48000, 512);
    if (argc > 2 && std::strcmp(argv[2], "-") != 0) {
        juce::StringArray notes;
        const auto err = p.openProject(juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]), notes);
        if (err.isNotEmpty()) { std::printf("%s\n", err.toRawUTF8()); return 1; }
    }
    const std::string scene = argc > 5 ? argv[5] : "";
    if (scene == "external") {
        p.runBridgeCommand(nlohmann::ordered_json::parse(R"J({"commands":[
            {"cmd":"layout","layout":"single","mode":"SYNTHS"},
            {"cmd":"track","track":1,"name":"LEAD","external":{"fxName":"VST3i: Vital (Vital Audio)","preset":"Analog Brass","program":4,
              "params":[{"name":"Filter 1 Cutoff","fxParam":40},{"name":"Filter 1 Resonance","fxParam":41},{"name":"Macro 1","fxParam":3},
                        {"name":"Pitch bend","kind":"PB"}]},"lanesForParams":true},
            {"cmd":"curve","track":1,"lane":1,"units":"norm","points":[[0,0.15],[0.5,0.9,0.5],[1,0.15]]},
            {"cmd":"curve","track":1,"lane":3,"points":[[0,0,0,1],[4,0.5,0,1],[8,1,0,1],[12,0.25,0,1],[16,0.25]]}]})J"));
        p.edit([](mt::Song& s) {
            const int notes[] = {60, -1, 63, -1, 67, -1, 70, 72, -1, 70, 67, -1, 63, -1, 65, -1};
            for (int i = 0; i < 16; ++i) s.patterns[0].at(0, i).note = int16_t(notes[i]);
            s.patterns[0].at(0, 0).vol = 110;
        });
    } else if (scene == "single" || scene == "matrix") {
        // what the Reaper bridge service sends: the plug-ins the track's MIDI reaches, with their real parameters
        nlohmann::ordered_json vital = nlohmann::ordered_json::array();
        const char* names[] = {"Macro 1", "Macro 2", "Macro 3", "Macro 4", "Osc 1 Level", "Osc 1 Wave Frame", "Osc 1 Unison Voices",
                               "Osc 1 Unison Detune", "Osc 2 Level", "Osc 2 Wave Frame", "Filter 1 Cutoff", "Filter 1 Resonance",
                               "Filter 1 Drive", "Filter 1 Mix", "Env 1 Attack", "Env 1 Decay", "Env 1 Sustain", "Env 1 Release",
                               "LFO 1 Frequency", "Chorus Dry/Wet", "Delay Feedback", "Reverb Dry/Wet", "Reverb Size", "Volume"};
        for (int i = 0; i < 24; ++i) vital.push_back(nlohmann::ordered_json::array({i * 3, names[i]}));
        nlohmann::ordered_json room = nlohmann::ordered_json::array({{0, "Mix"}, {1, "PreDelay"}, {2, "Decay"}, {3, "HighCut"}, {4, "LowCut"}});
        const int n = scene == "single" ? 1 : 4;
        nlohmann::ordered_json cmds = nlohmann::ordered_json::array();
        cmds.push_back({{"cmd", "layout"}, {"layout", n == 1 ? "single" : "multi"}, {"tracks", n}, {"mode", "MIDI OUT"}});
        const char* trackNames[] = {"LEAD", "BASS", "PAD", "KEYS"};
        nlohmann::ordered_json cat = {{"cmd", "fxCatalog"}, {"tracks", nlohmann::ordered_json::array()}};
        for (int t = 0; t < n; ++t) {
            cmds.push_back({{"cmd", "track"}, {"track", t + 1}, {"name", trackNames[t]}, {"external", {{"fxName", "Vital"}}}});
            cat["tracks"].push_back({{"track", t + 1}, {"fx", nlohmann::ordered_json::array({
                {{"name", "VST3i: Vital (Vital Audio)"}, {"guid", "{V" + std::to_string(t) + "}"}, {"where", trackNames[t]}, {"params", vital}},
                {{"name", "VST3: ValhallaRoom (Valhalla DSP, LLC)"}, {"guid", "{R" + std::to_string(t) + "}"}, {"where", trackNames[t]}, {"params", room}}})}});
        }
        cmds.push_back(cat);
        p.runBridgeCommand({{"commands", cmds}});
        p.edit([&](mt::Song& s) {
            for (int t = 0; t < n; ++t) {
                auto& tr = s.tracks[size_t(t)];
                const int picks[] = {10, 11, 12, 0, 1, 14, 17, 18, 19, 21};
                for (int k = 0; k < (n == 1 ? 10 : 3); ++k) {
                    const int e = tr.ext.paramFor(tr.ext.reach[0], picks[k] * 3, names[picks[k]]);
                    s.addAutoLane(t, mt::extParamId(e));
                }
                if (n == 1)
                    for (int k = 0; k < 4; ++k) s.addAutoLane(t, mt::extParamId(tr.ext.paramFor(tr.ext.reach[1], k, room[size_t(k)][1].get<std::string>())));
                const int notes[] = {60, -1, 63, -1, 67, -1, 70, 72, -1, 70, 67, -1, 63, -1, 65, -1};
                for (int i = 0; i < 16; ++i) {
                    auto& st = s.patterns[0].at(t, i);
                    st.note = int16_t(notes[i] < 0 ? -1 : notes[i] - 12 * t);
                    st.au[0] = int16_t(i * 8);
                    if (n == 1) { st.au[1] = int16_t(i % 4 == 0 ? 120 : -1); st.au[3] = int16_t(64 + 40 * std::sin(i * 0.8)); }
                }
                if (n == 1) {
                    auto& p0 = s.patterns[0];
                    std::snprintf(p0.at(0, 0).fx1, 3, "GL"); p0.at(0, 0).fv1 = 40;
                    std::snprintf(p0.at(0, 4).fx2, 3, "RT"); p0.at(0, 4).fv2 = 2;
                    std::snprintf(p0.at(0, 7).fx3, 3, "SD"); p0.at(0, 7).fv3 = 30;
                    std::snprintf(p0.at(0, 8).fx4, 3, "PR"); p0.at(0, 8).fv4 = 50;
                    p0.curves[0][4].pts = {{0, 0.2f, 0, false}, {8, 0.9f, 0.4f, false}, {16, 0.2f, 0, false}};
                }
            }
            // the MAX49: faders 1-3 on A1-A3 of every track, knobs on track 1, pads 1-4 on track 2's A1, button 1 a toggle
            auto& cs = s.controller.controls;
            for (int i = 0; i < 8; ++i) { cs[size_t(i)].msg = mt::CtlControl::CC; cs[size_t(i)].number = 20 + i; cs[size_t(i)].channel = 1; }
            for (int i = 8; i < 16; ++i) { cs[size_t(i)].msg = mt::CtlControl::CC; cs[size_t(i)].number = 70 + i - 8; cs[size_t(i)].channel = 1; }
            for (int i = 24; i < 32; ++i) { cs[size_t(i)].msg = mt::CtlControl::Note; cs[size_t(i)].number = 36 + i - 24; cs[size_t(i)].channel = 10; }
            cs[16].msg = mt::CtlControl::CC; cs[16].number = 102; cs[16].channel = 1;
            for (int f = 0; f < 3; ++f)
                for (int t = 0; t < n; ++t) cs[size_t(f)].targets.push_back({t, s.tracks[size_t(t)].autoParams[size_t(f)], 0.f, 1.f});
            for (int k = 0; k < 4 && n == 1; ++k) cs[size_t(8 + k)].targets.push_back({0, s.tracks[0].autoParams[size_t(3 + k)], 0.f, 1.f});
            if (n > 1) {
                for (int i = 24; i < 28; ++i) cs[size_t(i)].targets.push_back({1, s.tracks[1].autoParams[0], 0.f, 1.f});
                cs[16].targets.push_back({3, s.tracks[3].autoParams[2], 1.f, 0.f});
                cs[3].targets.push_back({2, s.tracks[2].autoParams[0], 0.25f, 0.75f});
            }
        });
    } else if (scene == "auto") {
        p.addAutoLane(0, "cutoff");
        p.runBridgeCommand(nlohmann::ordered_json::parse(R"J({"cmd":"curve","track":1,"lane":1,"units":"norm",
            "points":[[0,0.1],[0.25,0.9,-0.6],[0.5,0.3],[0.75,1,0.4],[1,0.1]]})J"));
    }
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    ed->setSize(argc > 4 ? std::atoi(argv[3]) : 1240, argc > 4 ? std::atoi(argv[4]) : 720);
    if (auto* me = dynamic_cast<MaxTrackerEditor*>(ed.get())) {
        if (scene == "auto" || scene == "external") me->showAutomation(true);
        if (scene == "matrix") me->showController(true);
    }
    ed->setVisible(true);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(600);
    const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    juce::File out(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
    out.deleteFile();
    juce::FileOutputStream os(out);
    return juce::PNGImageFormat().writeImageToStream(img, os) ? 0 : 1;
}
