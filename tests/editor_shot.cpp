// Renders the plugin window to a PNG without a host:
//   max_editor_shot out.png [project.json | -] [width height] [scene]
// scene: "auto" (a curve in the AUTOMATION box) or "external" (a 1-track tracker driving an external synth).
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
    } else if (scene == "auto") {
        p.addAutoLane(0, "cutoff");
        p.runBridgeCommand(nlohmann::ordered_json::parse(R"J({"cmd":"curve","track":1,"lane":1,"units":"norm",
            "points":[[0,0.1],[0.25,0.9,-0.6],[0.5,0.3],[0.75,1,0.4],[1,0.1]]})J"));
    }
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    ed->setSize(argc > 4 ? std::atoi(argv[3]) : 1240, argc > 4 ? std::atoi(argv[4]) : 720);
    if (!scene.empty())
        if (auto* me = dynamic_cast<MaxTrackerEditor*>(ed.get())) me->showAutomation(true);
    ed->setVisible(true);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(600);
    const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    juce::File out(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
    out.deleteFile();
    juce::FileOutputStream os(out);
    return juce::PNGImageFormat().writeImageToStream(img, os) ? 0 : 1;
}
