#include "PluginEditor.h"

#include "Util.h"

// ---- the song order: one cell per entry; click = show it, wheel = change its pattern ------------------------------
class MaxTrackerEditor::OrderStrip : public juce::Component {
public:
    explicit OrderStrip(MaxTrackerProcessor& p) : proc_(p) {}
    int selected = 0;
    std::function<void(int pattern)> onShow;

    void refresh() {
        std::vector<int> o;
        proc_.read([&](const mt::Song& s) { o = s.order; });
        const int playing = proc_.songModeParam()->get() ? proc_.sequencer().playOrder.load() : -1;
        if (o != order_ || playing != playing_) {
            order_ = o;
            playing_ = playing;
            selected = juce::jlimit(0, juce::jmax(0, int(order_.size()) - 1), selected);
            repaint();
        }
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(theme::bg);
        const int w = 30;
        g.setFont(theme::mono(12.f, true));
        for (int i = 0; i < int(order_.size()); ++i) {
            auto r = juce::Rectangle<int>(i * w - scroll_ * w, 0, w - 2, getHeight()).reduced(0, 2);
            if (r.getRight() < 0 || r.getX() > getWidth()) continue;
            g.setColour(i == playing_ ? theme::accent.withAlpha(0.6f) : i == selected ? theme::panel2.brighter(0.15f) : theme::panel2);
            g.fillRoundedRectangle(r.toFloat(), 2.f);
            if (i == selected) {
                g.setColour(theme::accent);
                g.drawRoundedRectangle(r.toFloat(), 2.f, 1.f);
            }
            g.setColour(i == playing_ ? juce::Colours::black : theme::text);
            g.drawText(juce::String(order_[size_t(i)] + 1).paddedLeft('0', 2), r, juce::Justification::centred);
        }
    }
    void mouseDown(const juce::MouseEvent& e) override {
        const int i = e.x / 30 + scroll_;
        if (i < 0 || i >= int(order_.size())) return;
        selected = i;
        repaint();
        if (onShow) onShow(order_[size_t(i)]);
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override {
        const int i = e.x / 30 + scroll_;
        if (e.mods.isShiftDown() || i < 0 || i >= int(order_.size())) {
            scroll_ = juce::jlimit(0, juce::jmax(0, int(order_.size()) - getWidth() / 30), scroll_ + (w.deltaY < 0 ? 1 : -1));
            repaint();
            return;
        }
        const int d = w.deltaY > 0 ? 1 : -1;
        proc_.edit([&](mt::Song& s) {
            if (i < int(s.order.size())) s.order[size_t(i)] = juce::jlimit(0, int(s.patterns.size()) - 1, s.order[size_t(i)] + d);
        });
        selected = i;
        refresh();
        if (onShow) onShow(order_[size_t(i)]);
    }

private:
    MaxTrackerProcessor& proc_;
    std::vector<int> order_;
    int playing_ = -1, scroll_ = 0;
};

// ---- MIDI: drag the pattern (Shift: the song) out into the host as a .mid; click for a menu -------------------------
class MaxTrackerEditor::MidiDrag : public juce::TextButton {
public:
    explicit MidiDrag(MaxTrackerEditor& ed) : juce::TextButton("MIDI"), ed_(ed) {
        setTooltip("Drag this into Reaper's arrange view: the pattern on screen as a MIDI item (Shift+drag: the whole song), "
                   "every track on its own channel with its automation as CC. Click for more.");
        setColour(juce::TextButton::buttonColourId, theme::onBg);
        setColour(juce::TextButton::textColourOffId, theme::onText);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (dragging_ || e.getDistanceFromDragStart() < 6) return;
        dragging_ = true;
        const bool song = e.mods.isShiftDown();
        const auto f = ed_.writeMidiTemp(song);
        if (f.existsAsFile()) juce::DragAndDropContainer::performExternalDragDropOfFiles({f.getFullPathName()}, false, this, [this] { dragging_ = false; });
        else dragging_ = false;
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (!dragging_ && e.getDistanceFromDragStart() < 6 && contains(e.getPosition())) showMenu();
        dragging_ = false;
        setState(juce::Button::buttonNormal);
    }

private:
    void showMenu() {
        juce::PopupMenu m;
        juce::Component::SafePointer<MaxTrackerEditor> sp(&ed_);
        m.addSectionHeader("PRINT AS MIDI");
        m.addItem("Save the pattern as .mid...", [sp] { if (sp) sp->saveMidi(false); });
        m.addItem("Save the song as .mid...", [sp] { if (sp) sp->saveMidi(true); });
        m.addSeparator();
        m.addItem("Tip: drag this button into Reaper for a MIDI item (Shift: the song)", false, false, nullptr);
        m.addItem("Tip: or record live: MODE MIDI OUT in a track's input FX, or the Control Hub's Print MIDI action", false, false, nullptr);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this));
    }
    MaxTrackerEditor& ed_;
    bool dragging_ = false;
};

// ---- the window ------------------------------------------------------------------------------------------------------
MaxTrackerEditor::MaxTrackerEditor(MaxTrackerProcessor& p) : AudioProcessorEditor(&p), proc_(p), grid_(p), panel_(p), autoBox_(p), ctl_(p) {
    // the theme shared by every MAX app and plugin on this computer (themes/MaxThemeJuce.h)
    themeStamp_ = maxthemes::sharedThemeStamp();
    setLookAndFeel(&lnf_);
    order_ = std::make_unique<OrderStrip>(p);
    midiDrag_ = std::make_unique<MidiDrag>(*this);
    addAndMakeVisible(*midiDrag_);
    autoBtn_.setTooltip("Show the AUTOMATION box: draw curves and shapes for the cursor's automation lanes");
    autoBtn_.setColour(juce::TextButton::buttonOnColourId, theme::autoLane.darker(0.3f));
    autoBtn_.onClick = [this] { showAutomation(!autoShown_); };
    addAndMakeVisible(autoBtn_);
    autoBox_.onStatus = [this](const juce::String& m) { setStatus(m); };
    addChildComponent(autoBox_);
    ctlBtn_.setTooltip("The CONTROLLER matrix: route the Akai MAX49's faders, knobs, buttons and pads (or any controller) to "
                       "automation lanes on any of the tracks, so the tracker passes your hands to every plug-in it drives");
    ctlBtn_.setColour(juce::TextButton::buttonOnColourId, theme::accent.darker(0.5f));
    ctlBtn_.onClick = [this] { showController(!ctlShown_); };
    addAndMakeVisible(ctlBtn_);
    ctl_.onStatus = [this](const juce::String& m) { setStatus(m); };
    ctl_.onClose = [this] { showController(false); };
    addChildComponent(ctl_);
    grid_.onShowCurve = [this](int t, int k) {
        if (!autoShown_) showAutomation(true);
        autoTrack_ = t;
        autoPattern_ = grid_.shownPattern();
        autoLane_ = k;
        autoBox_.setTarget(t, autoPattern_, k);
    };
    grid_.onShowController = [this] { showController(true); };

    logo_.setText("MAX TRACKER", juce::dontSendNotification);
    logo_.setFont(theme::mono(17.f, true));
    logo_.setColour(juce::Label::textColourId, theme::accent);
    addAndMakeVisible(logo_);

    mode_.addItemList(proc_.modeParam()->choices, 1);
    mode_.setTooltip("SYNTHS: the tracker plays its own synths (put it on its own track).\n"
                     "MIDI OUT: the patterns leave as MIDI (put it in a track's input FX to record them).\n"
                     "SYNTHS + MIDI: both.");
    modeAttach_ = std::make_unique<juce::ParameterAttachment>(
        *proc_.modeParam(), [this](float v) { mode_.setSelectedItemIndex(juce::roundToInt(v), juce::dontSendNotification); });
    modeAttach_->sendInitialUpdate();
    mode_.onChange = [this] { modeAttach_->setValueAsCompleteGesture(float(mode_.getSelectedItemIndex())); };
    addAndMakeVisible(mode_);

    auto toggle = [](juce::TextButton& b, bool on) { b.setToggleState(on, juce::dontSendNotification); };
    play_.setTooltip("Play / stop the tracker on its own clock (SPACE). With FOLLOW HOST on, the host's transport drives it.");
    play_.onClick = [this] { proc_.setInternalPlaying(!proc_.internalPlaying(), 0); };
    follow_.setTooltip("On: play with the host's transport, locked to its bars and tempo. Off: only the PLAY button starts it.");
    follow_.onClick = [this, toggle] {
        auto* prm = proc_.followParam();
        prm->setValueNotifyingHost(prm->get() ? 0.f : 1.f);
        toggle(follow_, prm->get());
    };
    songMode_.setTooltip("SONG: play the song order. Off: loop the pattern on screen (automate PATTERN to switch live).");
    songMode_.onClick = [this, toggle] {
        auto* prm = proc_.songModeParam();
        prm->setValueNotifyingHost(prm->get() ? 0.f : 1.f);
        toggle(songMode_, prm->get());
    };
    rec_.setTooltip("Record: notes played on the MIDI input are written into the pattern at the cursor track, and moving a knob of "
                    "the track's sound writes it into an automation lane (one is added for the knob if needed)");
    rec_.onClick = [this, toggle] { proc_.recordArmed.store(!proc_.recordArmed.load()); toggle(rec_, proc_.recordArmed.load()); };
    panic_.setTooltip("All notes off");
    panic_.onClick = [this] { proc_.panic(); setStatus("All notes off"); };
    newBtn_.setTooltip("New project: an 8-track tracker with MAX synths, a 1-track tracker that drives the next plug-in, or a multi-track "
                       "layout (one external instrument per track)");
    newBtn_.onClick = [this] { showNewMenu(); };
    openBtn_.setTooltip("Open a MAX Tracker project (.json saved from the web app or from here)");
    openBtn_.onClick = [this] { openProject(); };
    saveBtn_.setTooltip("Save the project as MAX Tracker .json (opens in the web app too). The plugin also saves it inside your Reaper project.");
    saveBtn_.onClick = [this] { saveProject(); };
    for (auto* b : {&play_, &follow_, &songMode_, &rec_, &panic_, &newBtn_, &openBtn_, &saveBtn_}) addAndMakeVisible(*b);
    rec_.setColour(juce::TextButton::buttonOnColourId, theme::bad.darker(0.3f));

    for (auto* l : {&bpm_, &patLabel_, &lenLabel_, &octLabel_, &stepLabel_}) {
        l->setFont(theme::mono(13.f, true));
        l->setJustificationType(juce::Justification::centred);
        addAndMakeVisible(*l);
    }
    bpm_.setTooltip("Tempo: the host's while it runs, else the project's");

    patPrev_.onClick = [this] { grid_.showPattern(juce::jmax(0, grid_.shownPattern() - 1)); };
    patNext_.onClick = [this] {
        int n = 1;
        proc_.read([&](const mt::Song& s) { n = int(s.patterns.size()); });
        grid_.showPattern(juce::jmin(n - 1, grid_.shownPattern() + 1));
    };
    patNew_.setTooltip("New empty pattern after this one");
    patNew_.onClick = [this] { editPatterns([](mt::Song& s, int cur) { return s.addPattern(s.patterns[size_t(cur)].length, cur); }); };
    patClone_.setTooltip("Copy this pattern");
    patClone_.onClick = [this] { editPatterns([](mt::Song& s, int cur) { return s.clonePattern(cur); }); };
    patDel_.setTooltip("Delete this pattern");
    patDel_.onClick = [this] { editPatterns([](mt::Song& s, int cur) { s.removePattern(cur); return juce::jmax(0, cur - 1); }); };
    auto setLen = [this](int d) {
        editPatterns([d](mt::Song& s, int cur) {
            auto& pat = s.patterns[size_t(cur)];
            const int len = pat.length;
            const int nl = d > 0 ? (len < 16 ? len + 1 : juce::jmin(mt::kMaxSteps, len + 16)) : (len <= 16 ? juce::jmax(1, len - 1) : len - 16);
            pat.resize(s.trackCount(), nl);
            return cur;
        });
    };
    lenDown_.onClick = [setLen] { setLen(-1); };
    lenUp_.onClick = [setLen] { setLen(1); };
    lenDown_.setTooltip("Pattern length (steps)");
    lenUp_.setTooltip("Pattern length (steps)");
    octDown_.onClick = [this] { grid_.octave = juce::jmax(0, grid_.octave - 1); updateBar(); };
    octUp_.onClick = [this] { grid_.octave = juce::jmin(8, grid_.octave + 1); updateBar(); };
    stepDown_.onClick = [this] { grid_.stepJump = juce::jmax(0, grid_.stepJump - 1); updateBar(); };
    stepUp_.onClick = [this] { grid_.stepJump = juce::jmin(16, grid_.stepJump + 1); updateBar(); };
    stepDown_.setTooltip("Rows the cursor moves after an entry");
    stepUp_.setTooltip("Rows the cursor moves after an entry");
    fx2_.setTooltip("Show the second FX lane");
    fx2_.onClick = [this] { grid_.showFx2 = !grid_.showFx2; fx2_.setToggleState(grid_.showFx2, juce::dontSendNotification); grid_.resized(); grid_.repaint(); };
    orderAdd_.setTooltip("Add the pattern on screen to the song order (after the selected entry)");
    orderAdd_.onClick = [this] {
        const int pat = grid_.shownPattern(), at = order_->selected;
        proc_.edit([&](mt::Song& s) { s.order.insert(s.order.begin() + juce::jlimit(0, int(s.order.size()), at + 1), pat); });
        order_->selected = at + 1;
        order_->refresh();
    };
    orderDel_.setTooltip("Remove the selected entry from the song order");
    orderDel_.onClick = [this] {
        const int at = order_->selected;
        proc_.edit([&](mt::Song& s) {
            if (s.order.size() > 1 && at < int(s.order.size())) s.order.erase(s.order.begin() + at);
        });
        order_->refresh();
    };
    for (auto* b : {&patPrev_, &patNext_, &patNew_, &patClone_, &patDel_, &lenDown_, &lenUp_, &octDown_, &octUp_, &stepDown_, &stepUp_,
                    &fx2_, &orderAdd_, &orderDel_})
        addAndMakeVisible(*b);

    order_->onShow = [this](int pattern) { grid_.showPattern(pattern); };
    addAndMakeVisible(*order_);

    themeBtn_.setTooltip("Theme: the same 103 themes as MAX Tracker, MaxSample, the MAX plugins and the Control Hub ReaPacks. "
                         "Shared: every MAX window on this computer follows it.");
    themeBtn_.onClick = [this] { showThemeMenu(); };
    addAndMakeVisible(themeBtn_);

    status_.setFont(theme::ui(12.f));
    status_.setColour(juce::Label::textColourId, theme::dim);
    addAndMakeVisible(status_);

    grid_.onStatus = [this](const juce::String& s) { setStatus(s); };
    grid_.onTrackChanged = [this] {
        proc_.selectedTrack.store(grid_.cursorTrack());
        panel_.setTrack(grid_.cursorTrack());
    };
    panel_.onStatus = [this](const juce::String& s) { setStatus(s); };
    panel_.onRecordAutomation = [this](int t, int lane, int v) { grid_.recordAutomation(t, lane, v); };
    addAndMakeVisible(grid_);
    addAndMakeVisible(panel_);

    // fx2 lane shown when the song uses it
    bool usesFx2 = false;
    proc_.read([&](const mt::Song& s) {
        for (const auto& pt : s.patterns)
            for (const auto& t : pt.tracks)
                for (const auto& st : t) usesFx2 = usesFx2 || st.fx2[0] != 0;
    });
    grid_.showFx2 = usesFx2;
    fx2_.setToggleState(usesFx2, juce::dontSendNotification);

    panel_.setTrack(proc_.selectedTrack.load());
    setResizable(true, true);
    setResizeLimits(1000, 560, 2600, 1600);
    setSize(1240, 720);
    if (proc_.lastStateError.isNotEmpty()) setStatus(proc_.lastStateError, true);
    else setStatus("Keys: Z S X D C... and Q 2 W 3 E... play notes, 1 = OFF, [ ] octave, arrows / TAB move, SPACE plays. "
                   "In Reaper, tick \"Send all keyboard input to plug-in\" in the FX window's + menu.", true);
    sendLookAndFeelChange();  // the children were added after setLookAndFeel: give them the theme's text boxes too
    panel_.restyle();
    startTimerHz(30);
    juce::MessageManager::callAsync([sp = juce::Component::SafePointer<PatternGrid>(&grid_)] { if (sp) sp->grabKeyboardFocus(); });
}

MaxTrackerEditor::~MaxTrackerEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void MaxTrackerEditor::setTheme(const juce::String& id, bool share) {
    if (share) {
        maxthemes::setSharedThemeId(id);
        themeStamp_ = maxthemes::sharedThemeStamp();
    }
    const juce::Colour was[] = {theme::accent, theme::dim, theme::text, theme::good, theme::bad, theme::warn};
    theme::apply(id);
    lnf_.refresh();
    const juce::Colour now[] = {theme::accent, theme::dim, theme::text, theme::good, theme::bad, theme::warn};
    // labels were given palette colours when they were made: move each one to the new palette
    std::function<void(juce::Component&)> remap = [&](juce::Component& c) {
        if (auto* l = dynamic_cast<juce::Label*>(&c)) {
            const auto col = l->findColour(juce::Label::textColourId);
            for (size_t i = 0; i < std::size(was); ++i)
                if (col == was[i]) { l->setColour(juce::Label::textColourId, now[i]); break; }
        }
        for (auto* ch : c.getChildren()) remap(*ch);
    };
    remap(*this);
    rec_.setColour(juce::TextButton::buttonOnColourId, theme::bad.darker(0.3f));
    midiDrag_->setColour(juce::TextButton::buttonColourId, theme::onBg);
    midiDrag_->setColour(juce::TextButton::textColourOffId, theme::onText);
    autoBtn_.setColour(juce::TextButton::buttonOnColourId, theme::autoLane.darker(0.3f));
    status_.setFont(theme::ui(12.f));
    sendLookAndFeelChange();
    panel_.restyle();
    repaint();
}

void MaxTrackerEditor::showThemeMenu() {
    maxthemes::themeMenu(theme::currentId(), 1).showMenuAsync(
        juce::PopupMenu::Options().withTargetComponent(&themeBtn_),
        [safe = juce::Component::SafePointer<MaxTrackerEditor>(this)](int r) {
            if (safe != nullptr && r > 0 && r <= maxthemes::kNumThemes) safe->setTheme(maxthemes::kThemes[r - 1].id, true);
        });
}

void MaxTrackerEditor::setStatus(const juce::String& s, bool sticky) {
    if (sticky) sticky_ = s;
    status_.setText(s, juce::dontSendNotification);
    statusTicks_ = sticky ? 0 : 30 * 6;
}

void MaxTrackerEditor::editPatterns(const std::function<int(mt::Song&, int)>& fn) {
    int show = 0;
    const int cur = grid_.shownPattern();
    proc_.edit([&](mt::Song& s) {
        const int c = juce::jlimit(0, int(s.patterns.size()) - 1, cur);
        show = fn(s, c);
        s.clampOrder();
    }, true);
    grid_.showPattern(show);
    updateBar();
}

void MaxTrackerEditor::updateBar() {
    int n = 1, len = 16;
    double songBpm = 120;
    proc_.read([&](const mt::Song& s) {
        n = int(s.patterns.size());
        const int p = juce::jlimit(0, n - 1, grid_.shownPattern());
        len = s.patterns[size_t(p)].length;
        songBpm = s.bpm;
    });
    patLabel_.setText("PAT " + juce::String(grid_.shownPattern() + 1).paddedLeft('0', 2) + "/" + juce::String(n).paddedLeft('0', 2),
                      juce::dontSendNotification);
    lenLabel_.setText("LEN " + juce::String(len), juce::dontSendNotification);
    octLabel_.setText("OCT " + juce::String(grid_.octave), juce::dontSendNotification);
    stepLabel_.setText("STEP " + juce::String(grid_.stepJump), juce::dontSendNotification);
    const bool host = proc_.hasHostTempo();
    bpm_.setText(juce::String(host ? proc_.currentBpm() : songBpm, 1) + (host ? " BPM" : " BPM*"), juce::dontSendNotification);
    bpm_.setColour(juce::Label::textColourId, proc_.hostPlaying() && proc_.followHost() ? theme::good : theme::text);
}

void MaxTrackerEditor::timerCallback() {
    grid_.refresh();
    panel_.refresh();
    order_->refresh();
    int note, vel;
    while (proc_.popRecordedNote(note, vel)) grid_.recordNote(note, vel);
    proc_.cursorRow.store(grid_.cursorRow());
    if (grid_.single() != wasSingle_) {  // the 1-track tracker: FX1-FX4 always show
        wasSingle_ = grid_.single();
        fx2_.setEnabled(!wasSingle_);
        fx2_.setButtonText(wasSingle_ ? "FX1-4" : "FX2");
        resized();
    }
    if (grid_.cursorTrack() != lastTrack_) {
        lastTrack_ = grid_.cursorTrack();
        proc_.selectedTrack.store(lastTrack_);
        panel_.setTrack(lastTrack_);
    }
    const bool playing = proc_.internalPlaying() || (proc_.hostPlaying() && proc_.followHost());
    play_.setButtonText(proc_.internalPlaying() ? "STOP" : "PLAY");
    play_.setToggleState(playing, juce::dontSendNotification);
    follow_.setToggleState(proc_.followHost(), juce::dontSendNotification);
    songMode_.setToggleState(proc_.songModeParam()->get(), juce::dontSendNotification);
    rec_.setToggleState(proc_.recordArmed.load(), juce::dontSendNotification);
    updateBar();
    if (++themeTicks_ >= 30) {  // once a second: follow a theme picked in another MAX window
        themeTicks_ = 0;
        const auto stamp = maxthemes::sharedThemeStamp();
        if (stamp != themeStamp_) {
            themeStamp_ = stamp;
            const auto id = maxthemes::sharedThemeId(theme::kDefaultTheme);
            if (id != theme::currentId()) setTheme(id, false);
        }
    }
    if (autoShown_) {
        const int lane = grid_.cursorLane();
        if (grid_.cursorTrack() != autoTrack_ || grid_.shownPattern() != autoPattern_ || (lane >= 0 && lane != autoLane_)) {
            autoTrack_ = grid_.cursorTrack();
            autoPattern_ = grid_.shownPattern();
            autoLane_ = lane;
            autoBox_.setTarget(autoTrack_, autoPattern_, lane);
        } else {
            autoBox_.refresh();
        }
    }
    if (statusTicks_ > 0 && --statusTicks_ == 0) status_.setText(sticky_, juce::dontSendNotification);
}

void MaxTrackerEditor::openProject() {
    chooser_ = std::make_unique<juce::FileChooser>("Open a MAX Tracker project", juce::File(), "*.json");
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        if (!f.existsAsFile()) return;
        juce::StringArray notes;
        const auto err = proc_.openProject(f, notes);
        if (err.isNotEmpty()) { setStatus(err, true); return; }
        bool usesFx2 = false;
        proc_.read([&](const mt::Song& s) {
            for (const auto& pt : s.patterns)
                for (const auto& t : pt.tracks)
                    for (const auto& st : t) usesFx2 = usesFx2 || st.fx2[0] != 0;
        });
        grid_.showFx2 = usesFx2;
        fx2_.setToggleState(usesFx2, juce::dontSendNotification);
        grid_.resized();
        setStatus("Opened " + f.getFileName() + (notes.isEmpty() ? juce::String() : "  ·  " + notes.joinIntoString("  ·  ")), true);
    });
}

void MaxTrackerEditor::saveProject() {
    chooser_ = std::make_unique<juce::FileChooser>("Save the project", juce::File(), "*.json");
    chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                              juce::FileBrowserComponent::warnAboutOverwriting,
                          [this](const juce::FileChooser& fc) {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              if (!f.hasFileExtension("json")) f = f.withFileExtension("json");
                              const auto err = proc_.saveProject(f);
                              setStatus(err.isEmpty() ? "Saved " + f.getFullPathName() : err, err.isNotEmpty());
                          });
}

void MaxTrackerEditor::showAutomation(bool on) {
    autoShown_ = on;
    autoBtn_.setToggleState(on, juce::dontSendNotification);
    autoBox_.setVisible(on);
    autoTrack_ = -1;
    resized();
}

void MaxTrackerEditor::showController(bool on) {
    ctlShown_ = on;
    ctlBtn_.setToggleState(on, juce::dontSendNotification);
    ctl_.setVisible(on);
    if (!on && proc_.learnControl.load() != -1) proc_.learnControl.store(-1);
    resized();
}

void MaxTrackerEditor::showNewMenu() {
    juce::PopupMenu m;
    juce::Component::SafePointer<MaxTrackerEditor> sp(this);
    auto start = [sp](std::function<mt::Song()> make, int mode, juce::String what) {
        return [sp, make, mode, what] {
            if (!sp) return;
            juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "New project", "Clear the song and start: " + what + "?", "NEW",
                                               "CANCEL", sp.getComponent(), juce::ModalCallbackFunction::create([sp, make, mode, what](int r) {
                                                   if (r == 0 || !sp) return;
                                                   auto s = make();
                                                   s.bpm = sp->proc_.currentBpm();
                                                   sp->proc_.read([&](const mt::Song& old) { s.controller = old.controller; });  // the rig's
                                                   sp->proc_.replaceSong(std::move(s));
                                                   if (mode >= 0) sp->proc_.modeParam()->setValueNotifyingHost(sp->proc_.modeParam()->convertTo0to1(float(mode)));
                                                   sp->setStatus("New: " + what, true);
                                               }));
        };
    };
    m.addSectionHeader("NEW PROJECT");
    m.addItem("8 tracks of MAX synths", start([] { return mt::Song::blank(8, 16); }, -1, "8 tracks of MAX synths"));
    m.addItem("1-track tracker: drives the plug-in after it", start([] { auto s = mt::Song::externalLayout(1, 16); s.layout = "single"; return s; }, -1,
                                                                    "a 1-track tracker for the plug-in after MAX Tracker (MIDI channel 1)"));
    juce::PopupMenu multi;
    for (int n : {2, 4, 6, 8, 12, 16})
        multi.addItem(juce::String(n) + " tracks (MIDI channels 1-" + juce::String(n) + ")",
                      start([n] { return mt::Song::externalLayout(n, 16); }, 1,
                            juce::String(n) + " tracks, each driving an instrument on its own MIDI channel (MODE: MIDI OUT)"));
    m.addSubMenu("Multi-track: one external instrument per track", multi);
    m.addSeparator();
    m.addItem("Tip: the Control Hub's MAX Tracker actions build the Reaper tracks, routing and presets for these", false, false, nullptr);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&newBtn_));
}

juce::File MaxTrackerEditor::writeMidiTemp(bool song) {
    mt::MidiExportOptions o;
    o.song = song;
    o.pattern = grid_.shownPattern();
    const auto bytes = proc_.exportMidi(o);
    auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("MAX Tracker MIDI");
    dir.createDirectory();
    const auto f = dir.getChildFile(song ? "MAX Tracker song.mid" : "MAX Tracker pattern " + juce::String(o.pattern + 1).paddedLeft('0', 2) + ".mid");
    if (!f.replaceWithData(bytes.data(), bytes.size())) { setStatus("Couldn't write " + f.getFullPathName(), true); return {}; }
    setStatus("Dragging " + f.getFileName() + ": drop it on a Reaper track");
    return f;
}

void MaxTrackerEditor::saveMidi(bool song) {
    chooser_ = std::make_unique<juce::FileChooser>(song ? "Save the song as MIDI" : "Save the pattern as MIDI", juce::File(), "*.mid");
    chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                              juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, song](const juce::FileChooser& fc) {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              if (!f.hasFileExtension("mid")) f = f.withFileExtension("mid");
                              mt::MidiExportOptions o;
                              o.song = song;
                              o.pattern = grid_.shownPattern();
                              const auto bytes = proc_.exportMidi(o);
                              const bool ok = f.replaceWithData(bytes.data(), bytes.size());
                              setStatus(ok ? "Saved " + f.getFullPathName() : "Couldn't write " + f.getFullPathName(), !ok);
                          });
}

void MaxTrackerEditor::newProject() {
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "New project", "Clear the song and start a new one?", "NEW", "CANCEL", this,
                                       juce::ModalCallbackFunction::create([this](int r) {
                                           if (r == 0) return;
                                           auto s = mt::Song::blank(8, 16);
                                           proc_.read([&](const mt::Song& old) { s.controller = old.controller; });  // the rig's
                                           proc_.replaceSong(std::move(s));
                                           setStatus("New project", true);
                                       }));
}

void MaxTrackerEditor::paint(juce::Graphics& g) {
    g.fillAll(theme::bg);
    g.setColour(theme::panel);
    g.fillRect(0, 0, getWidth(), 44);
    g.fillRect(0, 44, getWidth(), 32);
    g.setColour(theme::line);
    g.fillRect(0, 44, getWidth(), 1);
    g.fillRect(0, 76, getWidth(), 1);
    g.fillRect(0, getHeight() - 22, getWidth(), 1);
}

void MaxTrackerEditor::resized() {
    auto r = getLocalBounds();
    auto top = r.removeFromTop(44).reduced(8, 8);
    logo_.setBounds(top.removeFromLeft(130));
    mode_.setBounds(top.removeFromLeft(150));
    top.removeFromLeft(8);
    play_.setBounds(top.removeFromLeft(60));
    top.removeFromLeft(4);
    follow_.setBounds(top.removeFromLeft(104));
    top.removeFromLeft(4);
    songMode_.setBounds(top.removeFromLeft(56));
    top.removeFromLeft(4);
    rec_.setBounds(top.removeFromLeft(46));
    top.removeFromLeft(6);
    bpm_.setBounds(top.removeFromLeft(96));
    saveBtn_.setBounds(top.removeFromRight(56));
    top.removeFromRight(4);
    openBtn_.setBounds(top.removeFromRight(56));
    top.removeFromRight(4);
    newBtn_.setBounds(top.removeFromRight(50));
    top.removeFromRight(4);
    midiDrag_->setBounds(top.removeFromRight(52));
    top.removeFromRight(10);
    panic_.setBounds(top.removeFromRight(60));

    auto bar = r.removeFromTop(32).reduced(8, 4);
    bar.removeFromTop(1);
    patPrev_.setBounds(bar.removeFromLeft(24));
    patLabel_.setBounds(bar.removeFromLeft(86));
    patNext_.setBounds(bar.removeFromLeft(24));
    bar.removeFromLeft(4);
    patNew_.setBounds(bar.removeFromLeft(46));
    patClone_.setBounds(bar.removeFromLeft(54));
    patDel_.setBounds(bar.removeFromLeft(42));
    bar.removeFromLeft(8);
    lenDown_.setBounds(bar.removeFromLeft(20));
    lenLabel_.setBounds(bar.removeFromLeft(64));
    lenUp_.setBounds(bar.removeFromLeft(20));
    bar.removeFromLeft(8);
    octDown_.setBounds(bar.removeFromLeft(20));
    octLabel_.setBounds(bar.removeFromLeft(52));
    octUp_.setBounds(bar.removeFromLeft(20));
    bar.removeFromLeft(4);
    stepDown_.setBounds(bar.removeFromLeft(20));
    stepLabel_.setBounds(bar.removeFromLeft(58));
    stepUp_.setBounds(bar.removeFromLeft(20));
    bar.removeFromLeft(4);
    fx2_.setBounds(bar.removeFromLeft(40));
    bar.removeFromLeft(4);
    autoBtn_.setBounds(bar.removeFromLeft(92));
    bar.removeFromLeft(4);
    ctlBtn_.setBounds(bar.removeFromLeft(56));
    bar.removeFromLeft(12);
    orderAdd_.setBounds(bar.removeFromLeft(66));
    orderDel_.setBounds(bar.removeFromLeft(66));
    bar.removeFromLeft(6);
    order_->setBounds(bar);

    auto foot = r.removeFromBottom(22).reduced(8, 0);
    themeBtn_.setBounds(foot.removeFromRight(64).reduced(0, 2));
    status_.setBounds(foot);
    panel_.setBounds(r.removeFromRight(320));
    if (ctlShown_) ctl_.setBounds(r.removeFromBottom(juce::jlimit(180, 360, r.getHeight() * 2 / 5)));
    if (autoShown_) autoBox_.setBounds(r.removeFromBottom(juce::jlimit(150, 280, r.getHeight() * 2 / 5)));
    grid_.setBounds(r);
}
