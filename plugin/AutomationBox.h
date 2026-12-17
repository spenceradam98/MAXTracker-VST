// MAX Tracker plugin: the AUTOMATION box, under the pattern. It edits the curve of one automation lane of the cursor's
// track in the pattern on screen: draw it freehand (snapped to the grid or not), draw lines, move / bend / add / delete
// points, erase, or fill a range with one of 28 shapes (LFOs, ramps, envelopes, pumps, bounces, stairs, random, chaos,
// Euclidean gates...), then reshape it with the tools (invert, reverse, smooth, quantize, randomize, stretch, shift...).
// A lane with a curve plays the curve, smoothly between steps; without one it plays its step values.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"
#include "curves.hpp"

class AutomationBox : public juce::Component {
public:
    explicit AutomationBox(MaxTrackerProcessor& p);
    ~AutomationBox() override;
    /// Follow the cursor: track, the pattern on screen, and the lane the cursor is in (-1 = keep the current lane).
    void setTarget(int track, int pattern, int laneHint);
    /// Re-read the song when it changed; move the playhead (editor timer).
    void refresh();
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;
    std::function<void(const juce::String&)> onStatus;

    enum Tool { Draw = 0, Line, Edit, Erase };

private:
    void reload();
    void commit(const mt::Envelope& e, const juce::String& what);
    void pushUndo();
    void undo();
    void applyShape();
    void showToolsMenu();
    void showAddLaneMenu();
    void setTool(Tool t);
    // the range tools act on: the selection, else the whole pattern
    void range(double& x0, double& x1) const;
    juce::Rectangle<float> canvas() const { return canvas_.toFloat(); }
    double xToStep(float px) const;
    float stepToX(double s) const;
    float yToVal(float py) const;
    float valToY(double v) const;
    double snapX(double x) const;
    int hitPoint(juce::Point<float> p) const;
    void status(const juce::String& s) { if (onStatus) onStatus(s); }

    MaxTrackerProcessor& proc_;
    int track_ = 0, pattern_ = 0, lane_ = -1, version_ = -1, len_ = 16, stepsPerBeat_ = 4, playStep_ = -1;
    bool laneBound_ = false;
    juce::String laneLabel_;
    std::vector<int> stepVals_;  // the lane's step values (shown when there's no curve)
    mt::Envelope env_, base_;
    std::vector<mt::Envelope> undo_;
    std::vector<juce::Point<float>> stroke_;
    Tool tool_ = Draw;
    double sel0_ = 0, sel1_ = 0;  // selection (empty when sel1_ <= sel0_)
    bool selecting_ = false, dragging_ = false, bending_ = false;
    int dragIdx_ = -1, bendIdx_ = -1;
    float bendStartY_ = 0, bendStartT_ = 0;
    juce::Point<float> lineStart_, hover_{-1, -1};
    mt::Envelope clip_;
    double clipLen_ = 0;
    uint32_t seed_ = 1;

    juce::Rectangle<int> canvas_;
    juce::ComboBox laneBox_, snap_, shape_;
    juce::TextButton addLane_{"+ LANE"}, draw_{"DRAW"}, line_{"LINE"}, editT_{"EDIT"}, erase_{"ERASE"}, undoBtn_{"UNDO"},
        tools_{"TOOLS"}, clear_{"CLEAR"}, apply_{"APPLY"};
    juce::Slider cycles_, amount_, phase_, range_{juce::Slider::TwoValueHorizontal, juce::Slider::NoTextBox};
    juce::Label cyclesL_, amountL_, phaseL_, rangeL_, title_;
};
