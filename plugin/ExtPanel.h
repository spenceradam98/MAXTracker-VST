// MAX Tracker plugin: the EXTERNAL INSTRUMENT editor of a track (in the side panel). The track drives the plug-in after
// MAX Tracker in the FX chain (or any MIDI instrument): what it is, the program it starts on, and its parameters, each
// with the MIDI message that moves it, a slider that sends it now, and an automation-lane button.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

class ExtPanel : public juce::Component {
public:
    explicit ExtPanel(MaxTrackerProcessor& p);
    ~ExtPanel() override;
    /// Shows track t (re-reads it when the song changed, or always with `force`).
    void show(int t, bool force);
    void resized() override;
    void paint(juce::Graphics&) override;
    std::function<void(const juce::String&)> onStatus;
    std::function<void()> onLanesChanged;

private:
    struct Row;
    void edit(const std::function<void(mt::ExtTarget&, mt::Track&)>& fn);
    void rebuildRows();
    void layout();
    void laneButton(int i);

    MaxTrackerProcessor& proc_;
    int track_ = -1;
    mt::Track tr_;
    juce::Label targetLabel_, presetLabel_, progLabel_, bankLabel_, paramsLabel_, help_;
    juce::TextEditor target_, preset_;
    juce::ComboBox program_, bank_;
    juce::TextButton addParam_{"+ PARAM"}, addCcs_{"+ 8 CCs"};
    std::vector<std::unique_ptr<Row>> rows_;
    bool updating_ = false;
};
