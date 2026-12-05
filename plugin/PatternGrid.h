// MAX Tracker plugin: the pattern editor. Tracks side by side, one row per step, lanes NOTE INS VOL FX1 FV1 FX2 FV2.
// Keyboard entry like the app (QWERTY piano rows), block select / copy / paste, transpose, undo.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

#include "PluginProcessor.h"

class PatternGrid : public juce::Component, public juce::TooltipClient {
public:
    explicit PatternGrid(MaxTrackerProcessor& p);

    /// Pulls the song again when it changed or playback moved (editor timer).
    void refresh();
    void paint(juce::Graphics&) override;
    void resized() override { ensureVisible(); }
    bool keyPressed(const juce::KeyPress& k) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override;
    juce::String getTooltip() override { return {}; }

    void undo();
    void redo();
    void showPattern(int index);  // the editor switched pattern
    void recordNote(int midi, int velocity);  // a note played in on the MIDI input while REC is armed
    int shownPattern() const { return patIndex_; }

    int octave = 4, stepJump = 1;
    bool followPlay = true, showFx2 = true;
    std::function<void(const juce::String&)> onStatus;
    std::function<void()> onTrackChanged;  // the cursor moved to another track
    int cursorTrack() const { return cur_.track; }
    int cursorRow() const { return cur_.row; }

private:
    enum Field { Note = 0, Ins, Vol, Fx1, Fv1, Fx2, Fv2, NumFields };
    struct Cursor { int track = 0, field = 0, row = 0; };
    struct TrackInfo { juce::String name, sound; juce::Colour colour; bool mute = false, solo = false; int defaultInst = -1; };

    // layout (in characters of the mono font)
    int fieldCount() const { return showFx2 ? 7 : 5; }
    int trackChars() const { return showFx2 ? 24 : 18; }
    float charW() const { return charW_; }
    int rowH() const { return 16; }
    int headerH() const { return 42; }
    int rowNumW() const { return int(charW_ * 4); }
    int visibleRows() const { return juce::jmax(1, (getHeight() - headerH()) / rowH()); }
    int visibleTracks() const;
    juce::Rectangle<int> fieldRect(int track, int field, int row) const;
    bool hitTest(juce::Point<int> p, Cursor& out) const;

    void moveCursor(int dRow, int dField, bool extend);
    void moveTrack(int d);
    void ensureVisible();
    void clearTyped() { typed_.clear(); }
    juce::Rectangle<int> selection() const;  // x = first track, y = first row, w = tracks, h = rows
    bool hasSelection() const { return hasSel_; }

    void pushUndo();
    void editSteps(const std::function<void(mt::Pattern&)>& fn, bool sounds = false);
    void enterNote(int midi);
    void enterDigitOrLetter(juce::juce_wchar c);
    void clearField(bool wholeStep);
    void copySel(bool cut);
    void paste();
    void transpose(int semis);
    void insertGap(bool pull);
    void status(const juce::String& s) { if (onStatus) onStatus(s); }

    MaxTrackerProcessor& proc_;
    mt::Pattern pat_;
    std::vector<TrackInfo> tracks_;
    int patIndex_ = -1, version_ = -1, patCount_ = 1, playRow_ = -1;
    Cursor cur_, anchor_;
    bool hasSel_ = false;
    int firstTrack_ = 0, firstRow_ = 0;
    std::string typed_;
    float charW_ = 8.f;
    std::vector<std::pair<int, mt::Pattern>> undo_, redo_;
    static std::vector<std::vector<mt::Step>> clip_;  // [track][row]
};
