#include "ControllerMatrix.h"

#include <map>

#include "Theme.h"
#include "Util.h"

namespace {
constexpr int kRowH = 20, kHeadH = 36, kNameW = 92, kMsgW = 84, kModeW = 86, kMeterW = 46, kColW = 132;
constexpr int kLeftW = kNameW + kMsgW + kModeW + kMeterW;

juce::String msgText(const mt::CtlControl& c) {
    if (c.msg == mt::CtlControl::CC) return "CC " + juce::String(c.number) + (c.channel ? " CH" + juce::String(c.channel) : juce::String());
    if (c.msg == mt::CtlControl::Note) return util::utf8(mt::noteName(c.number)) + (c.channel ? " CH" + juce::String(c.channel) : juce::String());
    return "--";
}
}  // namespace

class ControllerMatrix::Grid : public juce::Component {
public:
    explicit Grid(ControllerMatrix& m) : m_(m) {}

    struct LaneInfo { std::string id; juce::String label; };
    struct TrackInfo { juce::String name; juce::Colour colour; std::vector<LaneInfo> lanes; std::vector<mt::FxPlugin> reach; };
    mt::ControllerMap map;
    std::vector<TrackInfo> tracks;
    std::map<int, int> values;  // control → last value
    std::map<int, juce::uint32> flash;
    int learning = -1;

    void layout() { setSize(kLeftW + kColW * juce::jmax(1, int(tracks.size())), kHeadH + kRowH * juce::jmax(1, int(map.controls.size()))); }

    void paint(juce::Graphics& g) override {
        g.fillAll(theme::bg);
        g.setColour(theme::panel);
        g.fillRect(0, 0, getWidth(), kHeadH);
        g.setFont(theme::ui(11.f, true));
        g.setColour(theme::dim);
        g.drawText("CONTROL", 6, 0, kNameW, kHeadH, juce::Justification::centredLeft);
        g.drawText("MESSAGE", kNameW, 0, kMsgW, kHeadH, juce::Justification::centredLeft);
        g.drawText("MODE", kNameW + kMsgW, 0, kModeW, kHeadH, juce::Justification::centredLeft);
        for (int t = 0; t < int(tracks.size()); ++t) {
            const int x = kLeftW + t * kColW;
            g.setColour(tracks[size_t(t)].colour);
            g.fillRect(x + 2, 2, kColW - 4, 3);
            g.setColour(theme::readable(tracks[size_t(t)].colour, theme::panel));
            g.setFont(theme::ui(12.f, true));
            g.drawText(juce::String(t + 1).paddedLeft('0', 2) + " " + tracks[size_t(t)].name, x + 4, 6, kColW - 8, 16, juce::Justification::centredLeft, true);
            g.setColour(theme::dim);
            g.setFont(theme::ui(10.f));
            g.drawText(juce::String(tracks[size_t(t)].lanes.size()) + " LANES", x + 4, 20, kColW - 8, 14, juce::Justification::centredLeft);
        }
        const auto now = juce::Time::getMillisecondCounter();
        for (int i = 0; i < int(map.controls.size()); ++i) {
            const auto& c = map.controls[size_t(i)];
            const int y = kHeadH + i * kRowH;
            if (i > 0 && map.controls[size_t(i - 1)].kind != c.kind) {
                g.setColour(theme::line);
                g.fillRect(0, y, getWidth(), 1);
            }
            g.setColour((i % 2) ? theme::panel.withAlpha(0.5f) : theme::bg);
            g.fillRect(0, y + 1, getWidth(), kRowH - 1);
            const bool lit = flash.count(i) && now - flash[i] < 400;
            if (i == learning) {
                g.setColour(theme::warn.withAlpha(0.3f));
                g.fillRect(0, y + 1, kLeftW, kRowH - 1);
            }
            g.setFont(theme::ui(12.f, true));
            g.setColour(lit ? theme::accent : theme::text);
            g.drawText(util::utf8(c.name), 6, y, kNameW - 6, kRowH, juce::Justification::centredLeft, true);
            g.setFont(theme::mono(12.f));
            g.setColour(i == learning ? theme::warn : c.msg == mt::CtlControl::None ? theme::dim : theme::text);
            g.drawText(i == learning ? juce::String("MOVE IT...") : msgText(c), kNameW, y, kMsgW, kRowH, juce::Justification::centredLeft, true);
            g.setColour(theme::dim);
            g.setFont(theme::ui(11.f));
            g.drawText(mt::ctlModeName(c.mode), kNameW + kMsgW, y, kModeW, kRowH, juce::Justification::centredLeft, true);
            // meter
            const int v = values.count(i) ? values[i] : -1;
            auto mr = juce::Rectangle<int>(kNameW + kMsgW + kModeW, y + 5, kMeterW - 8, kRowH - 10);
            g.setColour(theme::panel2);
            g.fillRect(mr);
            if (v >= 0) {
                g.setColour(lit ? theme::accent : theme::accent.withAlpha(0.5f));
                g.fillRect(mr.withWidth(juce::roundToInt(float(mr.getWidth()) * float(v) / 127.f)));
            }
            // cells
            for (int t = 0; t < int(tracks.size()); ++t) {
                const int x = kLeftW + t * kColW;
                juce::StringArray what;
                for (const auto& tg : c.targets)
                    if (tg.track == t) {
                        juce::String l = util::utf8(tg.param);
                        for (int k = 0; k < int(tracks[size_t(t)].lanes.size()); ++k)
                            if (tracks[size_t(t)].lanes[size_t(k)].id == tg.param) l = "A" + juce::String(k + 1) + " " + tracks[size_t(t)].lanes[size_t(k)].label;
                        if (tg.lo != 0.f || tg.hi != 1.f) l << " " << juce::roundToInt(tg.lo * 100) << "-" << juce::roundToInt(tg.hi * 100) << "%";
                        what.add(l);
                    }
                g.setColour(theme::line);
                g.fillRect(x, y, 1, kRowH);
                if (what.isEmpty()) {
                    g.setColour(theme::dim.withAlpha(0.35f));
                    g.setFont(theme::ui(11.f));
                    g.drawText("+", x, y, kColW, kRowH, juce::Justification::centred);
                } else {
                    g.setColour(theme::autoLane.withAlpha(lit ? 0.45f : 0.22f));
                    g.fillRect(x + 2, y + 2, kColW - 4, kRowH - 4);
                    g.setColour(theme::readable(theme::autoLane, theme::bg));
                    g.setFont(theme::ui(11.f, true));
                    g.drawText(what.size() == 1 ? what[0] : what[0] + " +" + juce::String(what.size() - 1), x + 5, y, kColW - 8, kRowH,
                               juce::Justification::centredLeft, true);
                }
            }
        }
    }

    void mouseDown(const juce::MouseEvent& e) override {
        const int row = (e.y - kHeadH) / kRowH;
        if (e.y < kHeadH || row < 0 || row >= int(map.controls.size())) return;
        if (e.x < kLeftW) controlMenu(row);
        else cellMenu(row, (e.x - kLeftW) / kColW);
    }

private:
    void edit(const std::function<void(mt::ControllerMap&, mt::Song&)>& fn) {
        m_.proc_.edit([&](mt::Song& s) { fn(s.controller, s); });
        m_.reload();
    }

    void controlMenu(int i) {
        juce::Component::SafePointer<ControllerMatrix> sp(&m_);
        const auto c = map.controls[size_t(i)];
        juce::PopupMenu m;
        m.addSectionHeader(util::utf8(c.name) + "  " + msgText(c));
        m.addItem("Learn: move the control now", [sp, i] {
            if (!sp) return;
            sp->proc_.learnControl.store(i);
            sp->grid_->learning = i;
            sp->grid_->repaint();
            sp->status("Move the control for this row (Esc cancels)");
        });
        juce::PopupMenu mode;
        for (int k = 0; k < mt::CtlControl::ModeCount; ++k) {
            const auto md = mt::CtlControl::Mode(k);
            static const char* hints[] = {"value follows the control", "each press flips 0 / 127", "127 while held, 0 on release",
                                          "a pad's hit strength"};
            mode.addItem(juce::String(mt::ctlModeName(md)) + "  -  " + hints[k], true, c.mode == md, [sp, i, md] {
                if (sp) sp->grid_->edit([&](mt::ControllerMap& cm, mt::Song&) { if (i < int(cm.controls.size())) cm.controls[size_t(i)].mode = md; });
            });
        }
        m.addSubMenu("Mode", mode);
        juce::PopupMenu ch;
        for (int k = 0; k <= 16; ++k)
            ch.addItem(k == 0 ? juce::String("Any channel") : "Channel " + juce::String(k), true, c.channel == k, [sp, i, k] {
                if (sp) sp->grid_->edit([&](mt::ControllerMap& cm, mt::Song&) { if (i < int(cm.controls.size())) cm.controls[size_t(i)].channel = k; });
            });
        m.addSubMenu("Channel", ch, c.msg != mt::CtlControl::None);
        juce::PopupMenu cc;
        for (int base = 0; base < 128; base += 16) {
            juce::PopupMenu part;
            for (int n = base; n < base + 16; ++n)
                part.addItem("CC " + juce::String(n), true, c.msg == mt::CtlControl::CC && c.number == n, [sp, i, n] {
                    if (sp) sp->grid_->edit([&](mt::ControllerMap& cm, mt::Song&) {
                        if (i >= int(cm.controls.size())) return;
                        cm.controls[size_t(i)].msg = mt::CtlControl::CC;
                        cm.controls[size_t(i)].number = n;
                    });
                });
            cc.addSubMenu(juce::String(base) + "-" + juce::String(base + 15), part);
        }
        m.addSubMenu("Set the CC by hand", cc);
        m.addSeparator();
        m.addItem("Forget the message", c.msg != mt::CtlControl::None, false, [sp, i] {
            if (sp) sp->grid_->edit([&](mt::ControllerMap& cm, mt::Song&) {
                if (i < int(cm.controls.size())) { cm.controls[size_t(i)].msg = mt::CtlControl::None; cm.controls[size_t(i)].number = -1; }
            });
        });
        m.addItem("Clear its lanes", !c.targets.empty(), false, [sp, i] {
            if (sp) sp->grid_->edit([&](mt::ControllerMap& cm, mt::Song&) { if (i < int(cm.controls.size())) cm.controls[size_t(i)].targets.clear(); });
        });
        m.addItem("Same lane on every track (like this row's first one)", !c.targets.empty(), false, [sp, i] {
            if (sp) sp->grid_->edit([&](mt::ControllerMap& cm, mt::Song& s) {
                if (i >= int(cm.controls.size()) || cm.controls[size_t(i)].targets.empty()) return;
                auto& c2 = cm.controls[size_t(i)];
                const auto first = c2.targets.front();
                // the lane number it is on its own track, then that lane on the others
                int lane = -1;
                const auto& ap = s.tracks[size_t(juce::jlimit(0, s.trackCount() - 1, first.track))].autoParams;
                for (size_t k = 0; k < ap.size(); ++k) if (ap[k] == first.param) lane = int(k);
                if (lane < 0) return;
                c2.targets.clear();
                for (int t = 0; t < s.trackCount(); ++t)
                    if (lane < int(s.tracks[size_t(t)].autoParams.size()) && !s.tracks[size_t(t)].autoParams[size_t(lane)].empty())
                        c2.targets.push_back({t, s.tracks[size_t(t)].autoParams[size_t(lane)], first.lo, first.hi});
            });
        });
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition());
    }

    void cellMenu(int i, int t) {
        if (t < 0 || t >= int(tracks.size())) return;
        juce::Component::SafePointer<ControllerMatrix> sp(&m_);
        const auto c = map.controls[size_t(i)];
        const auto& tr = tracks[size_t(t)];
        juce::PopupMenu m;
        m.addSectionHeader(util::utf8(c.name) + " > TRACK " + juce::String(t + 1) + " " + tr.name);
        if (tr.lanes.empty()) m.addItem("(this track has no automation lanes yet)", false, false, nullptr);
        for (int k = 0; k < int(tr.lanes.size()); ++k) {
            const auto id = tr.lanes[size_t(k)].id;
            if (id.empty()) continue;
            const mt::CtlTarget* cur = nullptr;
            for (const auto& tg : c.targets) if (tg.track == t && tg.param == id) cur = &tg;
            const bool on = cur != nullptr;
            m.addItem("A" + juce::String(k + 1) + "  " + tr.lanes[size_t(k)].label, true, on, [sp, i, t, id, on] {
                if (sp) sp->grid_->edit([&](mt::ControllerMap& cm, mt::Song&) {
                    if (i >= int(cm.controls.size())) return;
                    auto& tg = cm.controls[size_t(i)].targets;
                    if (on) tg.erase(std::remove_if(tg.begin(), tg.end(), [&](const mt::CtlTarget& x) { return x.track == t && x.param == id; }), tg.end());
                    else tg.push_back({t, id, 0.f, 1.f});
                });
            });
            if (on) {
                juce::PopupMenu range;
                const std::pair<float, float> ranges[] = {{0.f, 1.f}, {0.f, 0.5f}, {0.5f, 1.f}, {0.25f, 0.75f}, {1.f, 0.f}, {0.1f, 0.9f}};
                for (auto [lo, hi] : ranges)
                    range.addItem(juce::String(juce::roundToInt(lo * 100)) + "% to " + juce::String(juce::roundToInt(hi * 100)) + "%" + (hi < lo ? "  (inverted)" : ""),
                                  true, cur->lo == lo && cur->hi == hi, [sp, i, t, id, lo = lo, hi = hi] {
                                      if (sp) sp->grid_->edit([&](mt::ControllerMap& cm, mt::Song&) {
                                          if (i >= int(cm.controls.size())) return;
                                          for (auto& x : cm.controls[size_t(i)].targets)
                                              if (x.track == t && x.param == id) { x.lo = lo; x.hi = hi; }
                                      });
                                  });
                m.addSubMenu("   range of A" + juce::String(k + 1), range);
            }
        }
        // a new lane for one of the plug-in's real parameters, mapped straight away
        if (!tr.reach.empty()) {
            juce::PopupMenu plug;
            for (int fi = 0; fi < int(tr.reach.size()); ++fi) {
                const auto& fx = tr.reach[size_t(fi)];
                juce::PopupMenu pm;
                const int n = int(fx.params.size());
                for (int a = 0; a < n; a += 40) {
                    juce::PopupMenu chunk;
                    for (int p = a; p < juce::jmin(n, a + 40); ++p) {
                        const int pidx = fx.params[size_t(p)].first;
                        const std::string nm = fx.params[size_t(p)].second;
                        chunk.addItem(util::utf8(nm), [sp, i, t, fi, pidx, nm] {
                            if (!sp) return;
                            sp->grid_->edit([&](mt::ControllerMap& cm, mt::Song& s) {
                                if (t >= s.trackCount() || i >= int(cm.controls.size())) return;
                                auto& trk = s.tracks[size_t(t)];
                                if (fi >= int(trk.ext.reach.size())) return;
                                const auto fxc = trk.ext.reach[size_t(fi)];
                                const int e = trk.ext.paramFor(fxc, pidx, nm);
                                if (e < 0) return;
                                const auto id = mt::extParamId(e);
                                if (s.addAutoLane(t, id) < 0) return;
                                cm.controls[size_t(i)].targets.push_back({t, id, 0.f, 1.f});
                            });
                            sp->status("New lane for " + util::utf8(nm) + ", moved by " + util::utf8(sp->grid_->map.controls[size_t(i)].name));
                        });
                    }
                    if (n <= 40) pm = chunk;
                    else pm.addSubMenu(util::utf8(fx.params[size_t(a)].second).substring(0, 14) + " ...", chunk);
                }
                plug.addSubMenu(util::utf8(fx.name), pm);
            }
            m.addSubMenu("New lane for a plug-in parameter", plug);
        }
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition());
    }

    ControllerMatrix& m_;
};

ControllerMatrix::ControllerMatrix(MaxTrackerProcessor& p) : proc_(p) {
    grid_ = std::make_unique<Grid>(*this);
    view_.setViewedComponent(grid_.get(), false);
    view_.setScrollBarsShown(true, true);
    addAndMakeVisible(view_);
    title_.setFont(theme::ui(14.f, true));
    title_.setColour(juce::Label::textColourId, theme::accent);
    addAndMakeVisible(title_);
    hint_.setFont(theme::ui(11.f));
    hint_.setColour(juce::Label::textColourId, theme::dim);
    hint_.setText("Click a control to learn it; click a cell to pick the lanes it moves on that track (any number of tracks). "
                  "Right-click a lane name in the pattern: MAX49 / controller > Learn.",
                  juce::dontSendNotification);
    addAndMakeVisible(hint_);
    learnAll_.setTooltip("Learn every control in order: move FADER 1, then FADER 2... (Esc stops)");
    learnAll_.onClick = [this] { learnAll(); };
    absorb_.setClickingTogglesState(true);
    absorb_.setTooltip("On: messages the matrix knows stop here (they don't also play the track or pass through to MIDI THRU)");
    absorb_.onClick = [this] {
        const bool on = absorb_.getToggleState();
        proc_.edit([&](mt::Song& s) { s.controller.absorb = on; });
    };
    reset_.setTooltip("Back to the empty MAX49 layout (8 faders, 8 knobs, 8 buttons, 8 pads, nothing learned or mapped)");
    reset_.onClick = [this] {
        juce::Component::SafePointer<ControllerMatrix> sp(this);
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "Controller matrix", "Forget every learned control and mapping?", "RESET",
                                           "CANCEL", nullptr, juce::ModalCallbackFunction::create([sp](int r) {
                                               if (!sp || r == 0) return;
                                               sp->proc_.edit([](mt::Song& s) { s.controller = mt::ControllerMap::max49(); });
                                               sp->reload();
                                           }));
    };
    close_.onClick = [this] { if (onClose) onClose(); };
    for (auto* b : {&learnAll_, &absorb_, &reset_, &close_}) addAndMakeVisible(*b);
    setWantsKeyboardFocus(true);
    reload();
    startTimerHz(20);
}

ControllerMatrix::~ControllerMatrix() {
    stopTimer();
    if (proc_.learnControl.load() >= 0) proc_.learnControl.store(-1);
}

void ControllerMatrix::reload() {
    auto& g = *grid_;
    proc_.read([&](const mt::Song& s) {
        g.map = s.controller;
        g.tracks.clear();
        for (int t = 0; t < s.trackCount(); ++t) {
            const auto& tr = s.tracks[size_t(t)];
            Grid::TrackInfo ti;
            ti.name = util::utf8(tr.name);
            ti.colour = juce::Colour(tr.colour);
            for (int k = 0; k < int(tr.autoParams.size()); ++k)
                ti.lanes.push_back({tr.autoParams[size_t(k)], util::utf8(s.laneLabel(t, k)).toUpperCase()});
            if (tr.ext.enabled) ti.reach = tr.ext.reach;
            g.tracks.push_back(std::move(ti));
        }
    });
    title_.setText("CONTROLLER MATRIX  -  " + util::utf8(g.map.device).toUpperCase(), juce::dontSendNotification);
    absorb_.setToggleState(g.map.absorb, juce::dontSendNotification);
    g.layout();
    g.repaint();
    version_ = proc_.songVersion();
}

void ControllerMatrix::learnAll() {
    learnAllNext_ = 0;
    proc_.learnControl.store(0);
    grid_->learning = 0;
    grid_->repaint();
    status("LEARN ALL: move " + util::utf8(grid_->map.controls.empty() ? std::string("a control") : grid_->map.controls[0].name) + " (Esc stops)");
}

void ControllerMatrix::timerCallback() {
    // the processor drains the controller 30 times a second; the matrix shows what arrived
    if (proc_.ctlVersion.load() != ctlVersion_) {
        ctlVersion_ = proc_.ctlVersion.load();
        const auto now = juce::Time::getMillisecondCounter();
        for (const auto& mv : proc_.recentCtl)
            if (!mv.learned && mv.control >= 0) { grid_->values[mv.control] = mv.value; grid_->flash[mv.control] = now; }
        grid_->repaint();
    }
    if (proc_.lastLearned.isNotEmpty()) {
        status("Mapped " + proc_.lastLearned + " to the lane");
        proc_.lastLearned.clear();
    }
    const int learning = proc_.learnControl.load();
    if (learning != grid_->learning) {
        // a control was learned (the processor cleared learnControl): LEARN ALL moves on to the next one
        const int was = grid_->learning;
        grid_->learning = learning;
        if (learnAllNext_ >= 0 && learning < 0 && was >= 0) {
            learnAllNext_ = was + 1;
            if (learnAllNext_ < int(grid_->map.controls.size())) {
                proc_.learnControl.store(learnAllNext_);
                grid_->learning = learnAllNext_;
                status("LEARN ALL: now move " + util::utf8(grid_->map.controls[size_t(learnAllNext_)].name));
            } else {
                learnAllNext_ = -1;
                status("Every control learned");
            }
        }
        grid_->repaint();
    }
    if (proc_.songVersion() != version_) reload();
}

bool ControllerMatrix::keyPressed(const juce::KeyPress& k) {
    if (k == juce::KeyPress::escapeKey) {
        proc_.learnControl.store(-1);
        learnAllNext_ = -1;
        grid_->learning = -1;
        grid_->repaint();
        status("Learning stopped");
        return true;
    }
    return false;
}

void ControllerMatrix::paint(juce::Graphics& g) {
    g.fillAll(theme::panel);
    g.setColour(theme::line);
    g.fillRect(0, 0, getWidth(), 1);
}

void ControllerMatrix::resized() {
    auto r = getLocalBounds().reduced(6, 4);
    auto top = r.removeFromTop(24);
    close_.setBounds(top.removeFromRight(60));
    top.removeFromRight(4);
    reset_.setBounds(top.removeFromRight(60));
    top.removeFromRight(4);
    absorb_.setBounds(top.removeFromRight(70));
    top.removeFromRight(4);
    learnAll_.setBounds(top.removeFromRight(84));
    title_.setBounds(top.removeFromLeft(320));
    hint_.setBounds(top);
    r.removeFromTop(4);
    view_.setBounds(r);
}
