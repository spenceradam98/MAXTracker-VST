// MAX Tracker plugin: the CONTROLLER matrix. Each row is a control of the MIDI controller (the Akai MAX49's 8 faders,
// 8 knobs, 8 buttons and 8 pads, or anything else learned); each column is a tracker track. A cell says which of that
// track's automation lanes the control moves. One control can move lanes on any number of tracks at once, so the
// tracker becomes the bridge between the controller and every plug-in it drives: the control moves the lane, the
// lane's value goes to the MAX engine or out as the plug-in's linked CC, the lane's host parameter follows (Reaper can
// record it), and with REC armed the move is written into the lane.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

class ControllerMatrix : public juce::Component, private juce::Timer {
public:
    explicit ControllerMatrix(MaxTrackerProcessor& p);
    ~ControllerMatrix() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    std::function<void(const juce::String&)> onStatus;
    std::function<void()> onClose;

private:
    class Grid;
    void timerCallback() override;
    void reload();
    void learnAll();
    void status(const juce::String& s) { if (onStatus) onStatus(s); }

    MaxTrackerProcessor& proc_;
    std::unique_ptr<Grid> grid_;
    juce::Viewport view_;
    juce::Label title_, hint_;
    juce::TextButton learnAll_{"LEARN ALL"}, absorb_{"ABSORB"}, reset_{"RESET"}, close_{"CLOSE"};
    int version_ = -1, ctlVersion_ = -1;
    int learnAllNext_ = -1;  // LEARN ALL: the control being learned, in order
};
