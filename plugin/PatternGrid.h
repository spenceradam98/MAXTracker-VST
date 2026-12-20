// MAX Tracker plugin: the pattern editor. Tracks side by side, one row per step, lanes NOTE INS VOL FX1 FV1 FX2 FV2 and
// up to 8 automation lanes per track (each drives one parameter of the track's sound).
// Keyboard entry like the app (QWERTY piano rows); select by cell, lane (click its header) or track (click its name);
// copy / cut / paste / clear / interpolate; transpose; undo. Right-click a header or a cell for its menu.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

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
    juce::String getTooltip() override;

    void undo();
    void redo();
    void showPattern(int index);  // the editor switched pattern
    void recordNote(int midi, int velocity);  // a note played in on the MIDI input while REC is armed
    /// A knob moved with REC armed: writes `value` (0..127) into lane `lane` of track t at the playing row (or the cursor).
    void recordAutomation(int track, int lane, int value);
    int shownPattern() const { return patIndex_; }

    int octave = 4, stepJump = 1;
    bool followPlay = true, showFx2 = true;
    std::function<void(const juce::String&)> onStatus;
    std::function<void()> onTrackChanged;  // the cursor moved to another track
    std::function<void(int track, int lane)> onShowCurve;  // "Draw a curve": open the AUTOMATION box on this lane
    std::function<void()> onShowController;                // open the CONTROLLER matrix
    int cursorTrack() const { return cur_.track; }
    int cursorRow() const { return cur_.row; }
    /// The automation lane the cursor is in (0..31), or -1.
    int cursorLane() const { return cur_.field >= Au0 ? cur_.field - Au0 : -1; }

    enum Field { Note = 0, Ins, Vol, Fx1, Fv1, Fx2, Fv2, Fx3, Fv3, Fx4, Fv4, Au0, NumFields = Au0 + mt::kAutoLanes };
    /// The 1-track tracker (opened from the Control Hub): FX1-FX4 shown, up to 32 lanes, a taller header with the
    /// lanes' full names, and the lanes scroll sideways when they don't fit.
    bool single() const { return single_; }
    /// How many FX command lanes show (1-4).
    int fxShown() const { return single_ ? mt::kFxLanes : showFx2 ? 2 : 1; }

private:
    struct Cursor { int track = 0, field = 0, row = 0; };
    struct Lane { std::string id; juce::String label, tip; int param = -1; };  // an automation lane of a track
    struct TrackInfo {
        juce::String name, sound;
        juce::Colour colour;
        bool mute = false, solo = false;
        int defaultInst = -1;
        std::string engine;          // the engine the track's lanes address ("" = not an engine)
        bool ext = false;            // plays an external instrument
        std::vector<std::string> extNames;  // its parameters
        std::vector<mt::FxPlugin> reach;    // the plug-ins its MIDI reaches, with their real parameters (Reaper)
        int midiChannel = 1;
        std::vector<Lane> lanes;
    };
    struct ClipTrack { std::vector<int> fields; std::vector<mt::Step> steps; };

    // layout (in characters of the mono font)
    int baseEnd() const { return 10 + 6 * fxShown(); }
    int laneStride() const { return single_ ? 7 : 4; }  // characters per automation lane (wider in the 1-track view)
    int laneCount(int t) const { return t >= 0 && t < int(tracks_.size()) ? int(tracks_[size_t(t)].lanes.size()) : 0; }
    std::vector<int> fieldsOf(int t) const;
    bool hasField(int t, int f) const;
    int fieldIndex(int t, int f) const;
    int fieldChar(int f) const;
    static int fieldLen(int f);
    int trackChars(int t) const;
    int lanesFit(int t) const;   // how many automation lanes fit across (the 1-track view scrolls them)
    bool laneShown(int t, int f) const { return f < Au0 || t != 0 || !single_ || (f - Au0 >= firstLane_ && f - Au0 < firstLane_ + lanesFit(t)); }
    float trackX(int t) const;  // x of track t's column (t >= firstTrack_)
    float charW() const { return charW_; }
    int rowH() const { return 16; }
    int headerH() const { return single_ ? 92 : 60; }
    int laneRowY() const { return 42; }  // the lane-name row of the header (taller in the 1-track view: 3 lines per name)
    int rowNumW() const { return int(charW_ * 4); }
    int visibleRows() const { return juce::jmax(1, (getHeight() - headerH()) / rowH()); }
    int visibleTracks() const;
    juce::Rectangle<int> fieldRect(int track, int field, int row) const;
    int trackAt(int x) const;
    int fieldAt(int track, int x) const;
    bool hitTest(juce::Point<int> p, Cursor& out) const;

    void moveCursor(int dRow, int dField, bool extend);
    void moveTrack(int d);
    void ensureVisible();
    void clearTyped() { typed_.clear(); }
    // selection: columns (track, field) from the first to the last corner, rows r0..r1
    struct Sel { int t0, i0, t1, i1, r0, r1; };
    Sel selection() const;
    bool inSelection(int t, int f, int row) const;
    void forEachSelected(const std::function<void(int t, int f, int row)>& fn) const;
    void selectTrack(int t, bool extend);
    void selectLane(int t, int f, bool extend);

    void pushUndo();
    void editSteps(const std::function<void(mt::Pattern&)>& fn, bool sounds = false, bool undo = true);
    void enterNote(int midi);
    void enterDigitOrLetter(juce::juce_wchar c);
    void clearField(bool wholeStep);
    void copySel(bool cut);
    void paste();
    void interpolate();
    void transpose(int semis);
    void insertGap(bool pull);
    void setFxCommand(int t, int f, int row, const char* code);
    void status(const juce::String& s) { if (onStatus) onStatus(s); }
    void describeCursor();

    // menus
    void showHeaderMenu(int t, int f);  // f < 0: the track's menu
    void showCellMenu(int t, int f, int row);
    // the lane tools (the web app's lane-header menus)
    void addLaneTools(juce::PopupMenu& m, int t, int f);
    void addNoteTools(juce::PopupMenu& m, int t);
    void addCurveTools(juce::PopupMenu& m, int t, int k);
    void addControllerItems(juce::PopupMenu& m, int t, const std::string& paramId, const juce::String& label);
    /// The plug-ins this track's MIDI reaches, each with its real parameters (from Reaper). pick(plugin, param index, name).
    bool addPluginParamItems(juce::PopupMenu& m, int t, const std::function<void(int, int, const std::string&)>& pick);
    void pickPluginParam(int t, int plugin, int fxParam, const std::string& name, int lane);  // lane -1 = a new lane
    void laneTool(int t, const juce::String& what, const std::function<void(mt::Pattern&)>& fn);
    void addParamItems(juce::PopupMenu& m, int t, const std::function<void(const std::string&)>& pick, const std::string& current = {});
    void addLane(int t, const std::string& paramId);
    void setLaneParam(int t, int lane, const std::string& paramId);
    void removeLane(int t, int lane);
    void copyTrackSettings(int t);
    void pasteTrackSettings(int t);

    MaxTrackerProcessor& proc_;
    mt::Pattern pat_;
    std::vector<TrackInfo> tracks_;
    int patIndex_ = -1, version_ = -1, patCount_ = 1, playRow_ = -1;
    Cursor cur_, anchor_;
    bool hasSel_ = false;
    int firstTrack_ = 0, firstRow_ = 0, firstLane_ = 0;
    bool single_ = false;
    std::string typed_;
    float charW_ = 8.f;
    juce::uint32 lastRecUndo_ = 0;
    std::vector<std::pair<int, mt::Pattern>> undo_, redo_;
    static std::vector<ClipTrack> clip_;
    static std::optional<mt::Track> trackClip_;
};
