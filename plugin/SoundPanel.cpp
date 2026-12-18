#include "SoundPanel.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include "Theme.h"
#include "UserPatches.h"
#include "Util.h"

namespace syn = maxdesk::synth;

// ---- the engine's parameters: one row each (knob = slider, selector = menu, switch = toggle) ----------------------
class SoundPanel::ParamList : public juce::Component {
public:
    std::function<void(int, double)> onChange;
    std::function<void(int, int)> onGesture;  // knob grabbed (0) / released (2)
    std::function<void(int)> onLane;          // the lane button of a knob

    /// Which knobs drive an automation lane of the track (lane number per parameter, -1 = none).
    void setLanes(const std::vector<int>& laneOf, bool enabled) {
        for (auto& r : rows_) {
            if (!r->lane) continue;
            const int l = r->index < int(laneOf.size()) ? laneOf[size_t(r->index)] : -1;
            r->lane->setButtonText(l >= 0 ? "A" + juce::String(l + 1) : juce::String("+A"));
            r->lane->setToggleState(l >= 0, juce::dontSendNotification);
            r->lane->setEnabled(enabled);
            r->lane->setTooltip(!enabled ? juce::String("Automation lanes drive the sound the track plays: pick it in EDIT SOUND to use them")
                                : l >= 0 ? "Lane A" + juce::String(l + 1) + " of this track drives this knob (Reaper parameter T.. A" + juce::String(l + 1) +
                                               "). Click to remove the lane."
                                         : juce::String("Add an automation lane for this knob (a pattern lane + a Reaper parameter)"));
        }
    }

    void build(const syn::EngineSpec* spec, const syn::Patch& values) {
        rows_.clear();
        removeAllChildren();
        spec_ = spec;
        if (!spec) { setSize(getWidth(), 10); return; }
        // grouped like the tracker's panels
        std::vector<bool> placed(spec->params.size(), false);
        std::vector<std::pair<juce::String, std::vector<int>>> groups;
        for (const auto& g : spec->groups) {
            std::vector<int> ids;
            for (int i : g.params)
                if (i >= 0 && i < int(spec->params.size()) && !placed[size_t(i)]) { ids.push_back(i); placed[size_t(i)] = true; }
            if (!ids.empty()) groups.emplace_back(util::utf8(g.label).toUpperCase(), ids);
        }
        std::vector<int> rest;
        for (int i = 0; i < int(spec->params.size()); ++i)
            if (!placed[size_t(i)]) rest.push_back(i);
        if (!rest.empty()) groups.emplace_back("MORE", rest);
        for (auto& [label, ids] : groups) {
            auto row = std::make_unique<Row>();
            row->header = label;
            rows_.push_back(std::move(row));
            for (int i : ids) addRow(i, values);
        }
        layout();
    }

    void setValues(const syn::Patch& v) {
        for (auto& r : rows_) {
            if (r->index < 0 || r->index >= int(v.size())) continue;
            const double x = v[size_t(r->index)];
            if (r->slider && !r->slider->isMouseButtonDown()) { r->slider->setValue(x, juce::dontSendNotification); r->slider->updateText(); }
            if (r->combo) r->combo->setSelectedItemIndex(int(std::lround(x)), juce::dontSendNotification);
            if (r->toggle) r->toggle->setToggleState(x > 0.5, juce::dontSendNotification);
        }
    }

    void resized() override { layout(); }

    void paint(juce::Graphics& g) override {
        for (auto& r : rows_)
            if (r->index < 0) {
                g.setColour(theme::accent);
                g.setFont(theme::ui(11.5f, true));
                g.drawText(r->header, r->bounds.withTrimmedLeft(2), juce::Justification::bottomLeft);
                g.setColour(theme::line);
                g.fillRect(r->bounds.getX(), r->bounds.getBottom() - 1, r->bounds.getWidth(), 1);
            }
    }

private:
    struct Row {
        int index = -1;
        juce::String header;
        juce::Rectangle<int> bounds;
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::ComboBox> combo;
        std::unique_ptr<juce::ToggleButton> toggle;
        std::unique_ptr<juce::TextButton> lane;
    };

    void addRow(int i, const syn::Patch& values) {
        const auto& p = spec_->params[size_t(i)];
        auto row = std::make_unique<Row>();
        row->index = i;
        row->label = std::make_unique<juce::Label>("", util::utf8(p.label).toUpperCase());
        row->label->setFont(theme::ui(11.5f));
        row->label->setColour(juce::Label::textColourId, theme::dim);
        if (!p.hint.empty()) row->label->setTooltip(util::utf8(p.hint));
        addAndMakeVisible(*row->label);
        const double v = i < int(values.size()) ? values[size_t(i)] : p.init;
        if (p.kind == 's') {
            row->combo = std::make_unique<juce::ComboBox>();
            int id = 1;
            for (const auto& o : p.options) row->combo->addItem(util::utf8(o).toUpperCase(), id++);
            row->combo->setSelectedItemIndex(int(std::lround(v)), juce::dontSendNotification);
            row->combo->onChange = [this, i, c = row->combo.get()] { if (onChange) onChange(i, double(c->getSelectedItemIndex())); };
            addAndMakeVisible(*row->combo);
        } else if (p.kind == 'w') {
            row->toggle = std::make_unique<juce::ToggleButton>("");
            row->toggle->setToggleState(v > 0.5, juce::dontSendNotification);
            row->toggle->onClick = [this, i, t = row->toggle.get()] { if (onChange) onChange(i, t->getToggleState() ? 1.0 : 0.0); };
            addAndMakeVisible(*row->toggle);
        } else {
            row->slider = std::make_unique<juce::Slider>(juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
            const double lo = p.min, hi = p.max > p.min ? p.max : p.min + 1;
            juce::NormalisableRange<double> range(
                lo, hi, [p](double, double, double x) { return syn::fromNorm(p, x); },
                [p](double, double, double x) { return syn::toNorm(p, x); },
                [p](double, double, double x) { return syn::fromNorm(p, syn::toNorm(p, x)); });
            row->slider->setNormalisableRange(range);
            row->slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 62, 18);
            row->slider->textFromValueFunction = [p](double x) { return util::utf8(syn::display(p, x)); };
            row->slider->setDoubleClickReturnValue(true, p.init);
            row->slider->setValue(v, juce::dontSendNotification);
            row->slider->updateText();
            row->slider->onValueChange = [this, i, s = row->slider.get()] { if (onChange) onChange(i, s->getValue()); };
            row->slider->onDragStart = [this, i] { if (onGesture) onGesture(i, 0); };
            row->slider->onDragEnd = [this, i] { if (onGesture) onGesture(i, 2); };
            addAndMakeVisible(*row->slider);
            row->lane = std::make_unique<juce::TextButton>("+A");
            row->lane->setClickingTogglesState(false);
            row->lane->setColour(juce::TextButton::buttonOnColourId, theme::autoLane);
            row->lane->setColour(juce::TextButton::textColourOnId, juce::Colours::black);
            row->lane->onClick = [this, i] { if (onLane) onLane(i); };
            addAndMakeVisible(*row->lane);
        }
        rows_.push_back(std::move(row));
    }

    void layout() {
        int y = 0;
        const int w = getWidth();
        for (auto& r : rows_) {
            if (r->index < 0) {
                r->bounds = {0, y, w, 24};
                y += 26;
                continue;
            }
            r->bounds = {0, y, w, 22};
            r->label->setBounds(0, y, 98, 22);
            if (r->lane) r->lane->setBounds(98, y + 2, 26, 18);
            auto ctl = juce::Rectangle<int>(126, y + 1, w - 128, 20);
            if (r->slider) r->slider->setBounds(ctl);
            if (r->combo) r->combo->setBounds(ctl);
            if (r->toggle) r->toggle->setBounds(ctl.withWidth(30));
            y += 23;
        }
        if (getHeight() != y + 6) setSize(w, y + 6);
    }

    const syn::EngineSpec* spec_ = nullptr;
    std::vector<std::unique_ptr<Row>> rows_;
};

// ---- the panel ------------------------------------------------------------------------------------------------------
SoundPanel::SoundPanel(MaxTrackerProcessor& p) : proc_(p) {
    params_ = std::make_unique<ParamList>();
    auto setupLabel = [this](juce::Label& l, const juce::String& t) {
        l.setText(t, juce::dontSendNotification);
        l.setFont(theme::ui(11.5f, true));
        l.setColour(juce::Label::textColourId, theme::dim);
        addAndMakeVisible(l);
    };
    title_.setFont(theme::ui(15.f, true));
    addAndMakeVisible(title_);
    setupLabel(chLabel_, "MIDI CH");
    setupLabel(volLabel_, "LEVEL");
    setupLabel(panLabel_, "PAN");
    setupLabel(defLabel_, "PLAYS");
    setupLabel(soundLabel_, "EDIT SOUND");
    setupLabel(engineLabel_, "ENGINE");

    name_.setFont(theme::ui(13.f));
    name_.setTooltip("Track name");
    name_.onReturnKey = name_.onFocusLost = [this] {
        const auto n = name_.getText().trim().toUpperCase().substring(0, 24).toStdString();
        editTrack([&](mt::Track& t) { t.name = n; });
    };
    addAndMakeVisible(name_);

    for (int c = 1; c <= 16; ++c) channel_.addItem("CH " + juce::String(c), c);
    channel_.setTooltip("The MIDI channel this track's notes go out on (MIDI OUT mode)");
    channel_.onChange = [this] { if (!updating_) { const int c = channel_.getSelectedId(); editTrack([&](mt::Track& t) { t.midiChannel = c; }); } };
    addAndMakeVisible(channel_);

    vol_.setSliderStyle(juce::Slider::LinearHorizontal);
    vol_.setRange(0.0, 1.5, 0.01);
    vol_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 18);
    vol_.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v * 100)) + "%"; };
    vol_.setDoubleClickReturnValue(true, 0.8);
    vol_.onValueChange = [this] { if (!updating_) { const float v = float(vol_.getValue()); editTrack([&](mt::Track& t) { t.volume = v; }); } };
    addAndMakeVisible(vol_);
    pan_.setSliderStyle(juce::Slider::LinearHorizontal);
    pan_.setRange(-1.0, 1.0, 0.01);
    pan_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 18);
    pan_.textFromValueFunction = [](double v) {
        const int x = juce::roundToInt(v * 100);
        return x == 0 ? juce::String("C") : (x < 0 ? "L" + juce::String(-x) : "R" + juce::String(x));
    };
    pan_.setDoubleClickReturnValue(true, 0.0);
    pan_.updateText();
    vol_.updateText();
    pan_.onValueChange = [this] { if (!updating_) { const float v = float(pan_.getValue()); editTrack([&](mt::Track& t) { t.pan = v; }); } };
    addAndMakeVisible(pan_);

    hold_.setTooltip("On: a note sounds until the next note or OFF. Off: one step, like MAX Tracker");
    hold_.onClick = [this] { const bool on = hold_.getToggleState(); editTrack([&](mt::Track& t) { t.hold = on; }); };
    addAndMakeVisible(hold_);
    ownOut_.setTooltip("Play this track on its own output pair (Track N) instead of the main mix");
    ownOut_.onClick = [this] { const bool on = ownOut_.getToggleState(); editTrack([&](mt::Track& t) { t.ownOutput = on; }); };
    addAndMakeVisible(ownOut_);

    external_.setTooltip("On: this track plays an external instrument: the plug-in after MAX Tracker in the FX chain (or any MIDI "
                         "instrument on the track's channel). Its notes and automation leave as MIDI in every MODE, and its MAX sound is silent.");
    external_.onClick = [this] {
        const bool on = external_.getToggleState();
        editTrack([&](mt::Track& t) { t.ext.enabled = on; }, true);
        proc_.panic();
        refresh(true);
    };
    addAndMakeVisible(external_);
    ext_ = std::make_unique<ExtPanel>(p);
    ext_->onStatus = [this](const juce::String& m) { if (onStatus) onStatus(m); };
    ext_->onLanesChanged = [this] { proc_.edit([](mt::Song&) {}); };
    extView_.setViewedComponent(ext_.get(), false);
    extView_.setScrollBarsShown(true, false);
    addChildComponent(extView_);

    defaultInst_.setTooltip("What a note with no INS plays: the track's own sound, or a bank slot");
    defaultInst_.onChange = [this] {
        if (updating_) return;
        const int id = defaultInst_.getSelectedId();
        editTrack([&](mt::Track& t) { t.defaultInst = id <= 1 ? -1 : id - 1; }, true);
        target_ = id <= 1 ? -1 : id - 2;
        refresh(true);
    };
    addAndMakeVisible(defaultInst_);

    target_box_.setTooltip("Which sound to edit: the track's own, or one of the 48 bank slots");
    target_box_.onChange = [this] {
        if (updating_) return;
        const int id = target_box_.getSelectedId();
        target_ = id <= 1 ? -1 : id - 2;
        refresh(true);
    };
    addAndMakeVisible(target_box_);

    {
        int id = 1;
        engine_.addItem("EMPTY", 1000);
        engine_.addSeparator();
        for (const auto& c : util::engineChoices()) engine_.addItem(c.label, id++);
    }
    engine_.onChange = [this] {
        if (updating_) return;
        const int id = engine_.getSelectedId();
        if (id == 1000) {
            if (target_ < 0) return;  // a track always has a sound
            editSound([](mt::Sound& s) { s = mt::Sound{}; });
        } else if (id >= 1 && id <= int(util::engineChoices().size())) {
            const auto kind = util::engineChoices()[size_t(id - 1)].kind;
            editSound([&](mt::Sound& s) { util::setEngine(s, kind); });
            if (kind == "sample") loadSample();
        }
    };
    addAndMakeVisible(engine_);

    preset_.setTooltip("Your user patches, then the factory presets (MAX Tracker Mini firmware v10 patches)");
    savePatch_.setTooltip("Save this sound as a user patch for this synth (the factory presets are never changed)");
    savePatch_.onClick = [this] { saveUserPatch(); };
    addAndMakeVisible(savePatch_);
    preset_.onClick = [this] { showPresetMenu(); };
    prev_.onClick = [this] { stepPreset(-1); };
    next_.onClick = [this] { stepPreset(1); };
    loadSample_.onClick = [this] { loadSample(); };
    addAndMakeVisible(preset_);
    addAndMakeVisible(prev_);
    addAndMakeVisible(next_);
    addChildComponent(loadSample_);

    params_->onChange = [this](int index, double value) {
        editSound([&](mt::Sound& s) {
            const auto* spec = syn::engine(s.engine);
            if (!spec) return;
            auto patch = mt::patchOf(*spec, s);
            if (index < int(patch.size())) patch[size_t(index)] = value;
            s.patch = syn::patchToJson(*spec, patch);
            s.preset = -1;
        });
        paramMoved(index, value, 1);
    };
    params_->onGesture = [this](int index, int phase) {
        const auto* spec = syn::engine(sound_.engine);
        if (!spec || index >= int(spec->params.size())) return;
        const auto patch = mt::patchOf(*spec, sound_);
        paramMoved(index, patch[size_t(index)], phase);
    };
    params_->onLane = [this](int index) { laneButton(index); };
    viewport_.setViewedComponent(params_.get(), false);
    viewport_.setScrollBarsShown(true, false);
    addAndMakeVisible(viewport_);
    refresh(true);
}

SoundPanel::~SoundPanel() {
    viewport_.setViewedComponent(nullptr, false);
    extView_.setViewedComponent(nullptr, false);
}

bool SoundPanel::editingTrackSound() const {
    return sound_.isSynthEngine() && (trackDefault_ >= 1 ? target_ == trackDefault_ - 1 : target_ == -1);
}

// A knob moved (phase 1) or was grabbed / released (0 / 2). When it drives one of the track's lanes, the lane's host
// parameter follows (so Reaper records automation); with REC armed the value also goes into the pattern (a lane is
// added for the knob if it has none).
void SoundPanel::paramMoved(int index, double value, int phase) {
    if (!editingTrackSound()) return;
    const auto* spec = syn::engine(sound_.engine);
    if (!spec || index < 0 || index >= int(spec->params.size())) return;
    const auto& p = spec->params[size_t(index)];
    if (p.kind != 'k') return;
    const double norm = syn::toNorm(p, value);
    proc_.touchAutoParam(track_, p.id, norm, phase);
    if (phase != 1 || !proc_.recordArmed.load()) return;
    int lane = -1;
    for (size_t k = 0; k < lanes_.size(); ++k)
        if (lanes_[k] == p.id) lane = int(k);
    if (lane < 0) {
        lane = proc_.addAutoLane(track_, p.id);
        if (lane < 0) { if (onStatus) onStatus("REC: this track already has 8 automation lanes"); return; }
        refresh(true);
    }
    if (onRecordAutomation) onRecordAutomation(track_, lane, juce::roundToInt(norm * 127.0));
}

void SoundPanel::laneButton(int index) {
    const auto* spec = syn::engine(sound_.engine);
    if (!editingTrackSound() || !spec || index < 0 || index >= int(spec->params.size())) return;
    const auto& id = spec->params[size_t(index)].id;
    int lane = -1;
    for (size_t k = 0; k < lanes_.size(); ++k)
        if (lanes_[k] == id) lane = int(k);
    const int t = track_;
    if (lane >= 0) {
        proc_.edit([&](mt::Song& s) { s.removeAutoLane(t, lane); });
        if (onStatus) onStatus("Lane A" + juce::String(lane + 1) + " removed");
    } else {
        lane = proc_.addAutoLane(t, id);
        if (onStatus)
            onStatus(lane < 0 ? juce::String("A track has at most 8 automation lanes")
                              : "Lane A" + juce::String(lane + 1) + " added: write values in the pattern, or automate T" + juce::String(t + 1).paddedLeft('0', 2) +
                                    " A" + juce::String(lane + 1) + " in Reaper");
    }
    refresh(true);
}

void SoundPanel::setTrack(int t) {
    if (t == track_) return;
    track_ = t;
    target_ = -2;  // follow the track's default instrument
    refresh(true);
}

void SoundPanel::editTrack(const std::function<void(mt::Track&)>& fn, bool sounds) {
    const int t = track_;
    proc_.edit([&](mt::Song& s) { if (t < s.trackCount()) fn(s.tracks[size_t(t)]); }, sounds);
}

void SoundPanel::editSound(const std::function<void(mt::Sound&)>& fn) {
    const int t = track_, target = target_;
    proc_.edit([&](mt::Song& s) {
        if (target >= 0 && target < mt::kBankSlots) fn(s.bank[size_t(target)]);
        else if (t < s.trackCount()) fn(s.tracks[size_t(t)].own);
    }, true);
    refresh(true);
}

void SoundPanel::restyle() {
    shownKey_.clear();  // rebuild the parameter rows in the new theme's colours
    refresh(true);
}

void SoundPanel::refresh(bool force) {
    const int ver = proc_.songVersion();
    if (!force && ver == version_) return;
    version_ = ver;
    mt::Track tr;
    std::array<juce::String, mt::kBankSlots> slotNames;
    bool ok = false;
    proc_.read([&](const mt::Song& s) {
        if (s.trackCount() == 0) return;
        track_ = juce::jlimit(0, s.trackCount() - 1, track_);
        tr = s.tracks[size_t(track_)];
        if (target_ == -2) target_ = tr.defaultInst >= 1 ? tr.defaultInst - 1 : -1;
        sound_ = target_ >= 0 ? s.bank[size_t(target_)] : tr.own;
        trackDefault_ = tr.defaultInst;
        lanes_ = tr.autoParams;
        for (int i = 0; i < mt::kBankSlots; ++i) slotNames[size_t(i)] = s.bank[size_t(i)].valid() ? util::soundLabel(s.bank[size_t(i)]) : juce::String("-");
        ok = true;
    });
    if (!ok) return;
    const juce::ScopedValueSetter<bool> u(updating_, true);
    title_.setText("TRACK " + juce::String(track_ + 1).paddedLeft('0', 2), juce::dontSendNotification);
    title_.setColour(juce::Label::textColourId, theme::readable(juce::Colour(tr.colour), theme::panel));
    if (!name_.hasKeyboardFocus(true)) name_.setText(util::utf8(tr.name), false);
    name_.removeColour(juce::TextEditor::textColourId);  // follow the look's (theme's) text colour
    name_.applyColourToAllText(name_.findColour(juce::TextEditor::textColourId), false);
    channel_.setSelectedId(tr.midiChannel, juce::dontSendNotification);
    if (!vol_.isMouseButtonDown()) { vol_.setValue(tr.volume, juce::dontSendNotification); vol_.updateText(); }
    if (!pan_.isMouseButtonDown()) { pan_.setValue(tr.pan, juce::dontSendNotification); pan_.updateText(); }
    hold_.setToggleState(tr.hold, juce::dontSendNotification);
    ownOut_.setToggleState(tr.ownOutput, juce::dontSendNotification);
    external_.setToggleState(tr.ext.enabled, juce::dontSendNotification);
    extOn_ = tr.ext.enabled;
    channel_.setTooltip(extOn_ ? "The MIDI channel this track's notes and automation go out on, to its instrument"
                               : "The MIDI channel this track's notes go out on (MIDI OUT mode)");
    for (juce::Component* c : std::initializer_list<juce::Component*>{&defLabel_, &defaultInst_, &soundLabel_, &target_box_, &engineLabel_, &engine_,
                                                                     &viewport_, &vol_, &pan_, &volLabel_, &panLabel_, &ownOut_})
        c->setVisible(!extOn_);
    extView_.setVisible(extOn_);
    if (extOn_) ext_->show(track_, force);

    defaultInst_.clear(juce::dontSendNotification);
    target_box_.clear(juce::dontSendNotification);
    defaultInst_.addItem("TRACK SOUND", 1);
    target_box_.addItem("TRACK SOUND", 1);
    for (int i = 0; i < mt::kBankSlots; ++i) {
        const auto label = "SLOT " + juce::String(i + 1).paddedLeft('0', 2) + "  " + slotNames[size_t(i)];
        defaultInst_.addItem(label, i + 2);
        target_box_.addItem(label, i + 2);
    }
    defaultInst_.setSelectedId(tr.defaultInst >= 1 ? tr.defaultInst + 1 : 1, juce::dontSendNotification);
    target_box_.setSelectedId(target_ >= 0 ? target_ + 2 : 1, juce::dontSendNotification);

    int eid = 1000;
    for (size_t i = 0; i < util::engineChoices().size(); ++i)
        if (sound_.valid() && util::engineChoices()[i].kind == (sound_.isSample() ? std::string("sample") : sound_.engine)) eid = int(i) + 1;
    engine_.setSelectedId(eid, juce::dontSendNotification);

    const auto* bank = extOn_ ? nullptr : mt::presetBank(sound_.engine);
    preset_.setVisible(bank != nullptr);
    savePatch_.setVisible(bank != nullptr);
    prev_.setVisible(bank != nullptr);
    next_.setVisible(bank != nullptr);
    loadSample_.setVisible(!extOn_ && sound_.isSample());
    if (bank)
        preset_.setButtonText(sound_.preset >= 0 && sound_.preset < bank->count
                                  ? juce::String(sound_.preset + 1).paddedLeft('0', 3) + " " + util::utf8(bank->names[sound_.preset])
                                  : !sound_.name.empty() && util::utf8(sound_.name).toUpperCase() != util::engineLabel(sound_.engine)
                                        ? util::utf8(sound_.name).toUpperCase()
                                        : juce::String("CUSTOM PATCH"));
    if (sound_.isSample())
        loadSample_.setButtonText(sound_.sample ? "SAMPLE: " + util::utf8(sound_.name).toUpperCase() : juce::String("LOAD SAMPLE..."));

    rebuildParams();
    resized();
    repaint();
}

void SoundPanel::rebuildParams() {
    const auto* spec = sound_.isSynthEngine() ? syn::engine(sound_.engine) : nullptr;
    const std::string key = std::to_string(track_) + ":" + std::to_string(target_) + ":" + (spec ? spec->kind : std::string("-"));
    const auto values = spec ? mt::patchOf(*spec, sound_) : syn::Patch{};
    if (key != shownKey_) {
        shownKey_ = key;
        params_->setSize(juce::jmax(100, viewport_.getMaximumVisibleWidth()), 10);
        params_->build(spec, values);
        params_->sendLookAndFeelChange();  // the new sliders' text boxes were made before they had the window's look
    } else if (spec) {
        params_->setValues(values);
    }
    if (spec) {
        std::vector<int> laneOf(spec->params.size(), -1);
        for (size_t k = 0; k < lanes_.size(); ++k)
            if (const int i = spec->index(lanes_[k]); i >= 0) laneOf[size_t(i)] = int(k);
        params_->setLanes(laneOf, editingTrackSound());
    }
}

void SoundPanel::showPresetMenu() {
    const auto* b = mt::presetBank(sound_.engine);
    if (!b) return;
    const std::string engine = sound_.engine;
    const auto user = userpatches::list(engine);
    juce::PopupMenu menu;
    menu.addSectionHeader("USER PATCHES");
    if (user.empty()) menu.addItem("(none yet: SAVE stores this sound as one)", false, false, nullptr);
    for (size_t i = 0; i < user.size(); ++i)
        menu.addItem(10000 + int(i), user[i].name.toUpperCase(), true, sound_.preset < 0 && util::utf8(sound_.name) == user[i].name);
    if (!user.empty()) {
        juce::PopupMenu del;
        for (size_t i = 0; i < user.size(); ++i) del.addItem(20000 + int(i), user[i].name.toUpperCase());
        menu.addSubMenu("Delete a user patch", del);
    }
    menu.addItem(30000, "Show the user patch folder");
    menu.addSectionHeader("FACTORY PRESETS");
    std::vector<std::pair<juce::String, juce::PopupMenu>> groups;
    for (int i = 0; i < b->count; ++i) {
        const juce::String g = util::utf8(b->groups[i]).toUpperCase();
        auto it = std::find_if(groups.begin(), groups.end(), [&](auto& x) { return x.first == g; });
        if (it == groups.end()) { groups.emplace_back(g, juce::PopupMenu()); it = groups.end() - 1; }
        it->second.addItem(i + 1, juce::String(i + 1).paddedLeft('0', 3) + " " + util::utf8(b->names[i]), true, i == sound_.preset);
    }
    if (groups.size() == 1) {
        for (juce::PopupMenu::MenuItemIterator it(groups[0].second); it.next();) menu.addItem(it.getItem());
    } else {
        for (auto& [g, m] : groups) menu.addSubMenu(g.isEmpty() ? juce::String("PRESETS") : g, m);
    }
    juce::Component::SafePointer<SoundPanel> sp(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&preset_), [sp, user, engine](int r) {
        if (!sp || r <= 0) return;
        if (r >= 30000) {
            userpatches::root().createDirectory();
            const auto f = userpatches::folder(engine);
            (f.isDirectory() ? f : userpatches::root()).revealToUser();
        } else if (r >= 20000) {
            const auto& e = user[size_t(r - 20000)];
            e.file.moveToTrash();
            if (sp->onStatus) sp->onStatus("Deleted user patch " + e.name.toUpperCase() + " (it's in the trash)");
        } else if (r >= 10000) {
            const auto& e = user[size_t(r - 10000)];
            const auto patch = userpatches::load(e.file, engine);
            if (!patch) { if (sp->onStatus) sp->onStatus("Couldn't read " + e.file.getFullPathName()); return; }
            const auto name = e.name.toStdString();
            sp->editSound([&](mt::Sound& s) {
                if (s.engine != engine) return;
                s.patch = *patch;
                s.preset = -1;
                s.name = name;
            });
        } else {
            sp->editSound([r](mt::Sound& s) { util::applyPreset(s, r - 1); });
        }
    });
}

void SoundPanel::saveUserPatch() {
    if (!sound_.isSynthEngine()) return;
    saveDialog_ = std::make_unique<juce::AlertWindow>("Save user patch",
                                                      "A name for this " + util::engineLabel(sound_.engine) +
                                                          " patch. It's saved next to the factory presets, which stay as they are.",
                                                      juce::MessageBoxIconType::NoIcon, this);
    const bool named = !sound_.name.empty() && util::utf8(sound_.name).toUpperCase() != util::engineLabel(sound_.engine);
    saveDialog_->addTextEditor("name", named ? util::utf8(sound_.name) : juce::String("MY PATCH"));
    saveDialog_->addButton("SAVE", 1, juce::KeyPress(juce::KeyPress::returnKey));
    saveDialog_->addButton("CANCEL", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<SoundPanel> sp(this);
    saveDialog_->enterModalState(true, juce::ModalCallbackFunction::create([sp](int r) {
        if (!sp || !sp->saveDialog_) return;
        const auto name = sp->saveDialog_->getTextEditorContents("name").trim();
        sp->saveDialog_.reset();
        if (r != 1 || name.isEmpty()) return;
        if (userpatches::fileFor(sp->sound_.engine, name).existsAsFile()) {
            juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                             .withTitle("Replace user patch?")
                                             .withMessage("You already have a user patch called " + name.toUpperCase() + ". Replace it?")
                                             .withButton("REPLACE")
                                             .withButton("CANCEL")
                                             .withAssociatedComponent(sp.getComponent()),
                                         [sp, name](int rr) { if (sp && rr == 1) sp->writeUserPatch(name); });
            return;
        }
        sp->writeUserPatch(name);
    }), false);
}

void SoundPanel::writeUserPatch(const juce::String& name) {
    const auto* spec = syn::engine(sound_.engine);
    if (!spec) return;
    const auto err = userpatches::save(sound_.engine, name, syn::patchToJson(*spec, mt::patchOf(*spec, sound_)));
    if (err.isNotEmpty()) { if (onStatus) onStatus(err); return; }
    const auto n = name.toStdString();
    editSound([&](mt::Sound& s) { s.name = n; s.preset = -1; });
    if (onStatus) onStatus("Saved user patch " + name.toUpperCase() + " (" + userpatches::fileFor(sound_.engine, name).getFullPathName() + ")");
}

void SoundPanel::stepPreset(int d) {
    const auto* b = mt::presetBank(sound_.engine);
    if (!b || b->count == 0) return;
    const int i = ((juce::jmax(0, sound_.preset) + d) % b->count + b->count) % b->count;
    editSound([i](mt::Sound& s) { util::applyPreset(s, i); });
}

void SoundPanel::loadSample() {
    chooser_ = std::make_unique<juce::FileChooser>("Load a sample", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) {
        const auto f = fc.getResult();
        if (!f.existsAsFile()) return;
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(f));
        if (!r) { if (onStatus) onStatus("Can't read " + f.getFileName()); return; }
        const auto len = int(juce::jmin<juce::int64>(r->lengthInSamples, juce::int64(r->sampleRate * 60)));
        juce::AudioBuffer<float> b(int(juce::jmin(2u, r->numChannels)), juce::jmax(1, len));
        r->read(&b, 0, len, 0, true, b.getNumChannels() > 1);
        auto sd = std::make_shared<mt::SampleData>();
        sd->rate = r->sampleRate;
        for (int c = 0; c < b.getNumChannels(); ++c) sd->ch.emplace_back(b.getReadPointer(c), b.getReadPointer(c) + len);
        const auto name = f.getFileNameWithoutExtension().toUpperCase().toStdString();
        editSound([&](mt::Sound& s) {
            s = mt::Sound{};
            s.engine = "sample";
            s.name = name;
            s.sample = sd;
            s.rootFreq = 261.6255653005986;  // plays at its own pitch on C-4, as the app
        });
        if (onStatus) onStatus("Loaded " + f.getFileName() + " (plays at its own pitch on C-4)");
    });
}

void SoundPanel::paint(juce::Graphics& g) {
    g.fillAll(theme::panel);
    g.setColour(theme::line);
    g.fillRect(0, 0, 1, getHeight());
    if (!extOn_) g.fillRect(8, soundLabel_.getY() - 6, getWidth() - 16, 1);
}

void SoundPanel::resized() {
    auto r = getLocalBounds().reduced(10, 8);
    auto row = [&](int h) { auto x = r.removeFromTop(h); r.removeFromTop(4); return x; };
    {
        auto a = row(24);
        title_.setBounds(a.removeFromLeft(90));
        name_.setBounds(a);
    }
    auto labelled = [&](juce::Label& l, juce::Component& c) {
        auto a = row(22);
        l.setBounds(a.removeFromLeft(64));
        c.setBounds(a);
    };
    labelled(chLabel_, channel_);
    if (!extOn_) {
        labelled(volLabel_, vol_);
        labelled(panLabel_, pan_);
    }
    {
        auto a = row(22);
        hold_.setBounds(a.removeFromLeft(a.getWidth() / 2));
        ownOut_.setBounds(a);
    }
    external_.setBounds(row(22));
    if (extOn_) {
        r.removeFromTop(6);
        extView_.setBounds(r);
        ext_->setSize(juce::jmax(100, extView_.getMaximumVisibleWidth()), juce::jmax(10, ext_->getHeight()));
        ext_->resized();
        return;
    }
    labelled(defLabel_, defaultInst_);
    r.removeFromTop(10);
    soundLabel_.setBounds(row(16));
    target_box_.setBounds(row(22));
    labelled(engineLabel_, engine_);
    if (preset_.isVisible()) {
        auto a = row(24);
        prev_.setBounds(a.removeFromLeft(26));
        savePatch_.setBounds(a.removeFromRight(48));
        a.removeFromRight(4);
        next_.setBounds(a.removeFromRight(26));
        preset_.setBounds(a.reduced(3, 0));
    }
    if (loadSample_.isVisible()) loadSample_.setBounds(row(24));
    r.removeFromTop(4);
    viewport_.setBounds(r);
    params_->setSize(juce::jmax(100, viewport_.getMaximumVisibleWidth()), params_->getHeight());
}
