// MAX Tracker plugin window: transport and mode bar, pattern / song-order bar, the pattern editor and the sound panel.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

#include "AutomationBox.h"
#include "ControllerMatrix.h"
#include "PatternGrid.h"
#include "PluginProcessor.h"
#include "SoundPanel.h"
#include "Theme.h"

class MaxTrackerEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit MaxTrackerEditor(MaxTrackerProcessor&);
    ~MaxTrackerEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    /// Shows / hides the AUTOMATION box (the AUTOMATION button).
    void showAutomation(bool on);
    /// Shows / hides the CONTROLLER matrix (the MAX49 button).
    void showController(bool on);

private:
    class OrderStrip;
    class MidiDrag;
    void showNewMenu();
    void saveMidi(bool song);
    juce::File writeMidiTemp(bool song);
    void timerCallback() override;
    void setStatus(const juce::String& s, bool sticky = false);
    void openProject();
    void saveProject();
    void newProject();
    void editPatterns(const std::function<int(mt::Song&, int current)>& fn);  // returns the pattern to show
    void updateBar();
    void setTheme(const juce::String& id, bool share);
    void showThemeMenu();

    MaxTrackerProcessor& proc_;
    // the shared theme is applied before the look and the child components are made, so they start in its colours
    const bool themed_ = (theme::apply(maxthemes::sharedThemeId(theme::kDefaultTheme)), true);
    theme::LookAndFeel lnf_;
    PatternGrid grid_;
    SoundPanel panel_;
    std::unique_ptr<OrderStrip> order_;
    AutomationBox autoBox_;
    std::unique_ptr<MidiDrag> midiDrag_;
    juce::TextButton autoBtn_{"AUTOMATION"}, ctlBtn_{"MAX49"};
    ControllerMatrix ctl_;
    bool ctlShown_ = false, wasSingle_ = false;
    bool autoShown_ = false;
    int autoTrack_ = -1, autoPattern_ = -1, autoLane_ = -2;
    juce::TooltipWindow tooltips_{this, 600};

    juce::Label logo_, bpm_, patLabel_, lenLabel_, octLabel_, stepLabel_, status_;
    juce::ComboBox mode_;
    juce::TextButton play_{"PLAY"}, follow_{"FOLLOW HOST"}, songMode_{"SONG"}, rec_{"REC"}, panic_{"PANIC"};
    juce::TextButton newBtn_{"NEW"}, openBtn_{"OPEN"}, saveBtn_{"SAVE"};
    juce::TextButton patPrev_{"<"}, patNext_{">"}, patNew_{"NEW"}, patClone_{"CLONE"}, patDel_{"DEL"};
    juce::TextButton lenDown_{"-"}, lenUp_{"+"}, octDown_{"-"}, octUp_{"+"}, stepDown_{"-"}, stepUp_{"+"}, fx2_{"FX2"};
    juce::TextButton orderAdd_{"+ ORDER"}, orderDel_{"- ORDER"}, themeBtn_{"THEME"};
    juce::Time themeStamp_;
    int themeTicks_ = 0;
    std::unique_ptr<juce::FileChooser> chooser_;
    juce::String sticky_;
    int statusTicks_ = 0, barVersion_ = -1, lastTrack_ = -1;

    std::unique_ptr<juce::ParameterAttachment> modeAttach_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MaxTrackerEditor)
};
