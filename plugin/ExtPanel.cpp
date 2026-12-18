#include "ExtPanel.h"

#include "Theme.h"
#include "Util.h"

struct ExtPanel::Row {
    juce::TextEditor name;
    juce::ComboBox kind;
    juce::Slider number{juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft};
    juce::Slider value{juce::Slider::LinearHorizontal, juce::Slider::NoTextBox};
    juce::TextButton lane{"+A"}, del{"X"};
};

namespace {
// row controls rebuild the rows: run their edits after the control's own callback has returned
template <typename F>
void later(juce::Component* c, F fn) {
    juce::MessageManager::callAsync([sp = juce::Component::SafePointer<juce::Component>(c), fn] { if (sp) fn(); });
}
juce::String kindTip(mt::ExtParam::Kind k) {
    switch (k) {
        case mt::ExtParam::CC: return "Control change: 7-bit, controller 0-119";
        case mt::ExtParam::CC14: return "14-bit control change: the controller (0-31) carries the coarse value and controller + 32 the fine";
        case mt::ExtParam::PitchBend: return "Pitch bend (14-bit, the middle = no bend)";
        case mt::ExtParam::Aftertouch: return "Channel pressure (aftertouch)";
        case mt::ExtParam::Program: return "Program change: the value picks the program (0-127)";
        case mt::ExtParam::NRPN: return "NRPN: 14-bit, parameter number 0-16383";
        default: return {};
    }
}
}  // namespace

ExtPanel::ExtPanel(MaxTrackerProcessor& p) : proc_(p) {
    auto label = [this](juce::Label& l, const juce::String& t) {
        l.setText(t, juce::dontSendNotification);
        l.setFont(theme::ui(11.5f, true));
        l.setColour(juce::Label::textColourId, theme::dim);
        addAndMakeVisible(l);
    };
    label(targetLabel_, "TARGET");
    label(presetLabel_, "PRESET");
    label(progLabel_, "PROGRAM");
    label(bankLabel_, "BANK");
    label(paramsLabel_, "PARAMETERS");
    paramsLabel_.setColour(juce::Label::textColourId, theme::accent);
    help_.setFont(theme::ui(11.f));
    help_.setColour(juce::Label::textColourId, theme::dim);
    help_.setJustificationType(juce::Justification::topLeft);
    help_.setText("Put the instrument after MAX Tracker in this FX chain (or route this track's MIDI channel to it). "
                  "Its notes and automation leave as MIDI in every MODE. In Reaper, the Control Hub's MAX Tracker actions fill "
                  "in the parameters from the plug-in and link them for you; or map them with the plug-in's own MIDI learn.",
                  juce::dontSendNotification);
    addAndMakeVisible(help_);

    target_.setTooltip("The instrument this track drives (just a name here; the Control Hub fills it in)");
    preset_.setTooltip("The preset / Control Hub patch the routing loaded (a reminder; MAX Tracker doesn't load it)");
    for (auto* e : {&target_, &preset_}) {
        e->setFont(theme::ui(12.f));
        addAndMakeVisible(*e);
    }
    target_.onReturnKey = target_.onFocusLost = [this] {
        const auto t = target_.getText().trim().toStdString();
        edit([&](mt::ExtTarget& x, mt::Track&) { x.fxName = t; });
    };
    preset_.onReturnKey = preset_.onFocusLost = [this] {
        const auto t = preset_.getText().trim().toStdString();
        edit([&](mt::ExtTarget& x, mt::Track&) { x.preset = t; });
    };
    program_.addItem("-", 1);
    for (int i = 0; i < 128; ++i) program_.addItem(juce::String(i + 1), i + 2);
    program_.setTooltip("Program change sent when playback starts (1-128 as most synths count them; - = none)");
    program_.onChange = [this] {
        if (updating_) return;
        const int v = program_.getSelectedId() - 2;
        edit([&](mt::ExtTarget& x, mt::Track&) { x.program = v; });
    };
    bank_.addItem("-", 1);
    for (int i = 0; i < 128; ++i) bank_.addItem(juce::String(i), i + 2);
    bank_.setTooltip("Bank select (CC 0) sent before the program change (- = none)");
    bank_.onChange = [this] {
        if (updating_) return;
        const int v = bank_.getSelectedId() - 2;
        edit([&](mt::ExtTarget& x, mt::Track&) { x.bankMsb = v; });
    };
    addAndMakeVisible(program_);
    addAndMakeVisible(bank_);

    addParam_.setTooltip("Add a parameter: a name and the MIDI message that moves it");
    addParam_.onClick = [this] {
        edit([](mt::ExtTarget& x, mt::Track&) {
            if (int(x.params.size()) >= mt::kMaxExtParams) return;
            std::vector<bool> used(128, false);
            for (const auto& p : x.params)
                if (p.kind == mt::ExtParam::CC) used[size_t(juce::jlimit(0, 127, p.number))] = true;
            mt::ExtParam p;
            p.number = 74;
            for (int c : mt::extFreeCcs())
                if (!used[size_t(c)]) { p.number = c; break; }
            p.name = "CC " + std::to_string(p.number);
            x.params.push_back(p);
        });
    };
    addCcs_.setTooltip("Add the common synth CCs: cutoff 74, resonance 71, attack 73, release 72, brightness... (the MIDI 'sound controllers')");
    addCcs_.onClick = [this] {
        static const std::pair<const char*, int> kCommon[] = {{"Cutoff", 74}, {"Resonance", 71}, {"Attack", 73}, {"Release", 72},
                                                               {"Decay", 75}, {"Vibrato rate", 76}, {"Vibrato depth", 77}, {"Expression", 11}};
        edit([](mt::ExtTarget& x, mt::Track&) {
            for (const auto& c : kCommon)
                if (int(x.params.size()) < mt::kMaxExtParams) x.params.push_back({c.first, mt::ExtParam::CC, c.second, -1});
        });
    };
    addAndMakeVisible(addParam_);
    addAndMakeVisible(addCcs_);
}

ExtPanel::~ExtPanel() = default;

void ExtPanel::edit(const std::function<void(mt::ExtTarget&, mt::Track&)>& fn) {
    const int t = track_;
    proc_.edit([&](mt::Song& s) {
        if (t >= 0 && t < s.trackCount()) fn(s.tracks[size_t(t)].ext, s.tracks[size_t(t)]);
    });
    show(t, true);
}

void ExtPanel::show(int t, bool force) {
    mt::Track tr;
    bool ok = false;
    proc_.read([&](const mt::Song& s) {
        if (t >= 0 && t < s.trackCount()) { tr = s.tracks[size_t(t)]; ok = true; }
    });
    if (!ok) return;
    const bool sameShape = t == track_ && tr.ext.params.size() == tr_.ext.params.size();
    bool sameText = sameShape;
    if (sameShape)
        for (size_t i = 0; i < tr.ext.params.size(); ++i)
            sameText = sameText && tr.ext.params[i].name == tr_.ext.params[i].name && tr.ext.params[i].kind == tr_.ext.params[i].kind &&
                       tr.ext.params[i].number == tr_.ext.params[i].number;
    const bool lanesSame = t == track_ && tr.autoParams == tr_.autoParams;
    if (!force && sameText && lanesSame && tr.ext.fxName == tr_.ext.fxName && tr.ext.program == tr_.ext.program &&
        tr.ext.bankMsb == tr_.ext.bankMsb && tr.ext.preset == tr_.ext.preset)
        return;
    track_ = t;
    tr_ = tr;
    const juce::ScopedValueSetter<bool> u(updating_, true);
    if (!target_.hasKeyboardFocus(true)) target_.setText(util::utf8(tr.ext.fxName), false);
    if (!preset_.hasKeyboardFocus(true)) preset_.setText(util::utf8(tr.ext.preset), false);
    program_.setSelectedId(tr.ext.program + 2, juce::dontSendNotification);
    bank_.setSelectedId(tr.ext.bankMsb + 2, juce::dontSendNotification);
    paramsLabel_.setText("PARAMETERS (" + juce::String(int(tr.ext.params.size())) + ")", juce::dontSendNotification);
    if (!sameText || force) rebuildRows();
    // lane buttons
    for (size_t i = 0; i < rows_.size(); ++i) {
        int lane = -1;
        for (size_t k = 0; k < tr.autoParams.size(); ++k)
            if (tr.autoParams[k] == mt::extParamId(int(i))) lane = int(k);
        rows_[i]->lane.setButtonText(lane >= 0 ? "A" + juce::String(lane + 1) : juce::String("+A"));
        rows_[i]->lane.setToggleState(lane >= 0, juce::dontSendNotification);
    }
    layout();
}

void ExtPanel::rebuildRows() {
    // keep rows whose editor has focus? simpler: rebuild all (they hold no state the song doesn't)
    for (auto& r : rows_) {
        removeChildComponent(&r->name);
        removeChildComponent(&r->kind);
        removeChildComponent(&r->number);
        removeChildComponent(&r->value);
        removeChildComponent(&r->lane);
        removeChildComponent(&r->del);
    }
    rows_.clear();
    for (int i = 0; i < int(tr_.ext.params.size()); ++i) {
        const auto& p = tr_.ext.params[size_t(i)];
        auto r = std::make_unique<Row>();
        r->name.setText(util::utf8(p.name), false);
        r->name.setFont(theme::ui(11.5f));
        r->name.setTooltip(p.fxParam >= 0 ? "Linked to parameter " + juce::String(p.fxParam + 1) + " of " + util::utf8(tr_.ext.fxName)
                                          : juce::String("Parameter name"));
        r->name.onReturnKey = r->name.onFocusLost = [this, i, e = &r->name] {
            const auto n = e->getText().trim().toStdString();
            proc_.edit([&](mt::Song& s) {
                if (track_ < s.trackCount() && i < int(s.tracks[size_t(track_)].ext.params.size())) s.tracks[size_t(track_)].ext.params[size_t(i)].name = n;
            });
            tr_.ext.params[size_t(juce::jmin(i, int(tr_.ext.params.size()) - 1))].name = n;
            if (onLanesChanged) onLanesChanged();
        };
        for (int k = 0; k < mt::ExtParam::KindCount; ++k) r->kind.addItem(mt::extKindName(mt::ExtParam::Kind(k)), k + 1);
        r->kind.setSelectedId(int(p.kind) + 1, juce::dontSendNotification);
        r->kind.setTooltip(kindTip(p.kind));
        r->kind.onChange = [this, i, c = &r->kind] {
            if (updating_) return;
            const auto k = mt::ExtParam::Kind(c->getSelectedId() - 1);
            later(this, [this, i, k] { edit([&](mt::ExtTarget& x, mt::Track&) {
                if (i < int(x.params.size())) {
                    x.params[size_t(i)].kind = k;
                    if (k == mt::ExtParam::CC14) x.params[size_t(i)].number = juce::jmin(31, x.params[size_t(i)].number);
                }
            }); });
        };
        const int maxNum = p.kind == mt::ExtParam::NRPN ? 16383 : p.kind == mt::ExtParam::CC14 ? 31 : 119;
        r->number.setRange(0, maxNum, 1);
        r->number.setValue(p.number, juce::dontSendNotification);
        r->number.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 40, 18);
        r->number.setEnabled(p.kind == mt::ExtParam::CC || p.kind == mt::ExtParam::CC14 || p.kind == mt::ExtParam::NRPN);
        r->number.setTooltip("Controller / NRPN number");
        r->number.onValueChange = [this, i, sl = &r->number] {
            if (updating_) return;
            const int v = juce::roundToInt(sl->getValue());
            proc_.edit([&](mt::Song& s) {
                if (track_ < s.trackCount() && i < int(s.tracks[size_t(track_)].ext.params.size())) s.tracks[size_t(track_)].ext.params[size_t(i)].number = v;
            });
            if (i < int(tr_.ext.params.size())) tr_.ext.params[size_t(i)].number = v;
        };
        r->value.setRange(0.0, 1.0);
        r->value.setValue(0.5, juce::dontSendNotification);
        r->value.setTooltip("Move it to send the value now (and to record Reaper automation when a lane drives it)");
        r->value.onValueChange = [this, i, sl = &r->value] { proc_.sendExternalParam(track_, i, sl->getValue()); };
        r->value.onDragStart = [this, i, sl = &r->value] { proc_.touchAutoParam(track_, mt::extParamId(i), sl->getValue(), 0); };
        r->value.onDragEnd = [this, i, sl = &r->value] { proc_.touchAutoParam(track_, mt::extParamId(i), sl->getValue(), 2); };
        r->lane.setColour(juce::TextButton::buttonOnColourId, theme::autoLane);
        r->lane.setColour(juce::TextButton::textColourOnId, theme::autoLane.contrasting(1.f));
        r->lane.setTooltip("Add an automation lane for this parameter (pattern lane, curve, and a Reaper parameter); click again to remove it");
        r->lane.onClick = [this, i] { later(this, [this, i] { laneButton(i); }); };
        r->del.setTooltip("Remove this parameter");
        r->del.onClick = [this, i] { later(this, [this, i] {
            edit([&](mt::ExtTarget& x, mt::Track& t) {
                if (i >= int(x.params.size())) return;
                x.params.erase(x.params.begin() + i);
                // lanes follow: the removed one is unbound, the later ones move down
                for (auto& id : t.autoParams) {
                    const int e = mt::extParamIndex(id);
                    if (e == i) id.clear();
                    else if (e > i) id = mt::extParamId(e - 1);
                }
            });
            if (onLanesChanged) onLanesChanged();
        }); };
        for (juce::Component* c : std::initializer_list<juce::Component*>{&r->name, &r->kind, &r->number, &r->value, &r->lane, &r->del})
            addAndMakeVisible(c);
        rows_.push_back(std::move(r));
    }
}

void ExtPanel::laneButton(int i) {
    const auto id = mt::extParamId(i);
    int lane = -1;
    for (size_t k = 0; k < tr_.autoParams.size(); ++k)
        if (tr_.autoParams[k] == id) lane = int(k);
    const int t = track_;
    if (lane >= 0) {
        proc_.edit([&](mt::Song& s) { s.removeAutoLane(t, lane); });
        if (onStatus) onStatus("Lane A" + juce::String(lane + 1) + " removed");
    } else {
        lane = proc_.addAutoLane(t, id);
        if (onStatus)
            onStatus(lane < 0 ? juce::String("A track has at most 8 automation lanes")
                              : "Lane A" + juce::String(lane + 1) + " added: draw it in the AUTOMATION box, type values in the pattern, or automate T" +
                                    juce::String(t + 1).paddedLeft('0', 2) + " A" + juce::String(lane + 1) + " in Reaper");
    }
    if (onLanesChanged) onLanesChanged();
    show(t, true);
}

void ExtPanel::paint(juce::Graphics& g) {
    g.setColour(theme::line);
    g.fillRect(0, paramsLabel_.getY() - 3, getWidth(), 1);
}

void ExtPanel::resized() { layout(); }

void ExtPanel::layout() {
    const int w = getWidth();
    int y = 0;
    auto line = [&](juce::Label& l, juce::Component& c) {
        l.setBounds(0, y, 64, 22);
        c.setBounds(66, y, w - 66, 22);
        y += 26;
    };
    line(targetLabel_, target_);
    line(presetLabel_, preset_);
    progLabel_.setBounds(0, y, 64, 22);
    program_.setBounds(66, y, (w - 66) / 2 - 30, 22);
    bankLabel_.setBounds(66 + (w - 66) / 2 - 26, y, 40, 22);
    bank_.setBounds(66 + (w - 66) / 2 + 16, y, w - (66 + (w - 66) / 2 + 16), 22);
    y += 32;
    paramsLabel_.setBounds(0, y, w - 150, 20);
    addCcs_.setBounds(w - 146, y, 70, 20);
    addParam_.setBounds(w - 72, y, 72, 20);
    y += 26;
    for (auto& r : rows_) {
        // name | kind | number  /  value slider | lane | x
        r->name.setBounds(0, y, w - 150, 20);
        r->kind.setBounds(w - 148, y, 60, 20);
        r->number.setBounds(w - 86, y, 86, 20);
        y += 22;
        r->value.setBounds(0, y, w - 60, 18);
        r->lane.setBounds(w - 56, y, 30, 18);
        r->del.setBounds(w - 24, y, 24, 18);
        y += 24;
    }
    help_.setBounds(0, y + 4, w, 70);
    y += 80;
    if (getHeight() != y) setSize(w, y);
}
