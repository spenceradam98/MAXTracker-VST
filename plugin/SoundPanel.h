// MAX Tracker plugin: the side panel for the cursor's track: its MIDI channel, level, pan, HOLD, output, default
// instrument, and the sound editor (the track's own sound or any of the 48 bank slots: engine, preset, every parameter,
// or a sample).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#include "ExtPanel.h"
#include "PluginProcessor.h"

class SoundPanel : public juce::Component {
public:
    explicit SoundPanel(MaxTrackerProcessor& p);
    ~SoundPanel() override;
    void setTrack(int t);
    /// After a theme change: rebuilds the rows that were coloured when they were made.
    void restyle();
    /// Re-reads the song when it changed (editor timer).
    void refresh(bool force = false);
    void paint(juce::Graphics&) override;
    void resized() override;
    std::function<void(const juce::String&)> onStatus;
    /// A knob of the track's sound moved with REC armed: (track, lane, value 0..127) to write into the pattern.
    std::function<void(int, int, int)> onRecordAutomation;

private:
    class ParamList;
    void editTrack(const std::function<void(mt::Track&)>& fn, bool sounds = false);
    void editSound(const std::function<void(mt::Sound&)>& fn);
    void showPresetMenu();
    void stepPreset(int d);
    void saveUserPatch();
    void writeUserPatch(const juce::String& name);
    void loadSample();
    void rebuildParams();
    bool editingTrackSound() const;  // the panel shows the sound the track's lanes drive
    void paramMoved(int index, double value, int phase);
    void laneButton(int index);

    MaxTrackerProcessor& proc_;
    int track_ = 0, target_ = -1;  // target: -1 = the track's own sound, else bank slot 0..47
    int version_ = -1;
    std::string shownKey_;  // what the parameter list was built for
    mt::Sound sound_;       // copy of the shown sound
    int trackDefault_ = -1; // the track's default instrument (slot 1..48, -1 = own sound)
    std::vector<std::string> lanes_;  // the track's automation lanes
    juce::Label title_, chLabel_, volLabel_, panLabel_, defLabel_, soundLabel_, engineLabel_;
    juce::TextEditor name_;
    juce::ComboBox channel_, defaultInst_, target_box_, engine_;
    juce::Slider vol_, pan_;
    juce::ToggleButton hold_{"HOLD NOTES"}, ownOut_{"OWN OUTPUT"}, external_{"EXTERNAL INSTRUMENT"};
    std::unique_ptr<ExtPanel> ext_;
    juce::Viewport extView_;
    bool extOn_ = false;
    juce::TextButton preset_, prev_{"<"}, next_{">"}, savePatch_{"SAVE"}, loadSample_{"LOAD SAMPLE..."};
    std::unique_ptr<juce::AlertWindow> saveDialog_;
    juce::Viewport viewport_;
    std::unique_ptr<ParamList> params_;
    std::unique_ptr<juce::FileChooser> chooser_;
    bool updating_ = false;
};
