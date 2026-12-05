// Renders the plugin window to a PNG without a host:  max_editor_shot out.png [project.json] [width height]
#include <cstdlib>

#include "PluginProcessor.h"

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2) return 2;
    MaxTrackerProcessor p;
    p.prepareToPlay(48000, 512);
    if (argc > 2) {
        juce::StringArray notes;
        const auto err = p.openProject(juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]), notes);
        if (err.isNotEmpty()) { std::printf("%s\n", err.toRawUTF8()); return 1; }
    }
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    ed->setSize(argc > 4 ? std::atoi(argv[3]) : 1240, argc > 4 ? std::atoi(argv[4]) : 720);
    ed->setVisible(true);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
    const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    juce::File out(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
    out.deleteFile();
    juce::FileOutputStream os(out);
    return juce::PNGImageFormat().writeImageToStream(img, os) ? 0 : 1;
}
