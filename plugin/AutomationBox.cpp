#include "AutomationBox.h"

#include "Theme.h"
#include "Util.h"

namespace syn = maxdesk::synth;

namespace {
const double kSnaps[] = {0, 0.25, 0.5, 1, 2, 4};
const char* kSnapNames[] = {"SNAP OFF", "SNAP 1/4 STEP", "SNAP 1/2 STEP", "SNAP STEP", "SNAP 2 STEPS", "SNAP BEAT"};

void styleLabel(juce::Label& l, const juce::String& t) {
    l.setText(t, juce::dontSendNotification);
    l.setFont(theme::ui(11.f, true));
    l.setColour(juce::Label::textColourId, theme::dim);
    l.setJustificationType(juce::Justification::centredRight);
}
}  // namespace

AutomationBox::AutomationBox(MaxTrackerProcessor& p) : proc_(p) {
    setWantsKeyboardFocus(true);
    title_.setText("AUTOMATION", juce::dontSendNotification);
    title_.setFont(theme::mono(12.f, true));
    title_.setColour(juce::Label::textColourId, theme::autoLane);
    addAndMakeVisible(title_);

    laneBox_.setTooltip("The lane to edit (the cursor's track; moving the cursor into a lane picks it)");
    laneBox_.onChange = [this] {
        const int id = laneBox_.getSelectedId();
        if (id >= 1 && id <= mt::kAutoLanes) { lane_ = id - 1; version_ = -1; reload(); }
    };
    addAndMakeVisible(laneBox_);
    addLane_.setTooltip("Add an automation lane for a parameter of this track's sound (or of its external instrument)");
    addLane_.onClick = [this] { showAddLaneMenu(); };
    addAndMakeVisible(addLane_);

    struct T { juce::TextButton* b; Tool t; const char* tip; };
    for (auto x : {T{&draw_, Draw, "Draw freehand (with SNAP: one held value per grid cell). Shift+drag selects a range in any tool."},
                   T{&line_, Line, "Drag a straight line"},
                   T{&editT_, Edit, "Drag points; double-click adds one; Alt/Cmd+drag a segment bends it; right-click a point for more"},
                   T{&erase_, Erase, "Drag across points to remove them"}}) {
        x.b->setTooltip(x.tip);
        x.b->setClickingTogglesState(false);
        x.b->onClick = [this, t = x.t] { setTool(t); };
        x.b->setColour(juce::TextButton::buttonOnColourId, theme::autoLane.darker(0.2f));
        addAndMakeVisible(*x.b);
    }
    for (int i = 0; i < 6; ++i) snap_.addItem(kSnapNames[i], i + 1);
    snap_.setSelectedId(4, juce::dontSendNotification);
    snap_.setTooltip("Grid for drawing and points (QUANTIZE in TOOLS uses it too)");
    addAndMakeVisible(snap_);
    undoBtn_.onClick = [this] { undo(); };
    undoBtn_.setTooltip("Undo the last curve edit (Cmd/Ctrl+Z here)");
    tools_.onClick = [this] { showToolsMenu(); };
    tools_.setTooltip("Reshape the selection (or the whole curve): invert, reverse, smooth, quantize, randomize, stretch, shift, copy / paste, bake...");
    clear_.onClick = [this] {
        mt::Envelope e;
        commit(e, "Curve removed: the lane plays its step values again");
    };
    clear_.setTooltip("Remove the curve (the lane plays its step values again)");
    for (auto* b : {&undoBtn_, &tools_, &clear_}) addAndMakeVisible(*b);

    for (int i = 0; i < int(mt::Shape::Count); ++i) shape_.addItem(mt::shapeName(mt::Shape(i)), i + 1);
    shape_.setSelectedId(1, juce::dontSendNotification);
    shape_.onChange = [this] {
        const auto sh = mt::Shape(shape_.getSelectedId() - 1);
        shape_.setTooltip(mt::shapeHint(sh));
        // sensible counts for the shapes that count things
        switch (sh) {
            case mt::Shape::RandomSH: case mt::Shape::SmoothRandom: case mt::Shape::Drunk: case mt::Shape::Chaos: cycles_.setValue(16); break;
            case mt::Shape::Euclid: cycles_.setValue(16); amount_.setValue(5.0 / 16.0); break;
            case mt::Shape::StairsUp: case mt::Shape::StairsDown: cycles_.setValue(8); break;
            case mt::Shape::Pump: cycles_.setValue(4); break;
            default: break;
        }
    };
    shape_.setTooltip(mt::shapeHint(mt::Shape::Sine));
    addAndMakeVisible(shape_);
    auto knob = [this](juce::Slider& s, juce::Label& l, const juce::String& name, double lo, double hi, double v, double step, const juce::String& tip) {
        s.setSliderStyle(juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 18);
        s.setRange(lo, hi, step);
        s.setValue(v, juce::dontSendNotification);
        s.setTooltip(tip);
        styleLabel(l, name);
        addAndMakeVisible(s);
        addAndMakeVisible(l);
    };
    knob(cycles_, cyclesL_, "CYCLES", 0.25, 64, 1, 0.25, "Repeats of the shape across the range (or how many values / steps / gates)");
    cycles_.setSkewFactorFromMidPoint(4);
    knob(amount_, amountL_, "AMOUNT", 0, 1, 0.5, 0.01, "The shape's own control: pulse width, curve depth, sustain, stride, gates on...");
    knob(phase_, phaseL_, "PHASE", 0, 1, 0, 0.01, "Where in its cycle the shape starts");
    range_.setRange(0, 1, 0.01);
    range_.setMinAndMaxValues(0, 1, juce::dontSendNotification);
    range_.setTooltip("The shape's low and high values (of the lane's whole range)");
    styleLabel(rangeL_, "RANGE");
    addAndMakeVisible(range_);
    addAndMakeVisible(rangeL_);
    apply_.setTooltip("Fill the selection (or the whole pattern) with the shape");
    apply_.setColour(juce::TextButton::buttonColourId, theme::autoLane.darker(0.5f));
    apply_.onClick = [this] { applyShape(); };
    addAndMakeVisible(apply_);
    setTool(Draw);
}

AutomationBox::~AutomationBox() = default;

void AutomationBox::setTool(Tool t) {
    tool_ = t;
    draw_.setToggleState(t == Draw, juce::dontSendNotification);
    line_.setToggleState(t == Line, juce::dontSendNotification);
    editT_.setToggleState(t == Edit, juce::dontSendNotification);
    erase_.setToggleState(t == Erase, juce::dontSendNotification);
    repaint();
}

void AutomationBox::setTarget(int track, int pattern, int laneHint) {
    bool changed = track != track_ || pattern != pattern_;
    if (laneHint >= 0 && laneHint != lane_) { lane_ = laneHint; changed = true; }
    if (track != track_) { sel0_ = sel1_ = 0; if (laneHint < 0) lane_ = -1; }
    track_ = track;
    pattern_ = pattern;
    if (changed) { undo_.clear(); version_ = -1; }
    refresh();
}

void AutomationBox::refresh() {
    const int pv = proc_.sequencer().playPattern.load();
    const int ps = pv == pattern_ ? proc_.sequencer().playStep.load() : -1;
    if (ps != playStep_) { playStep_ = ps; repaint(); }
    if (proc_.songVersion() != version_ && !dragging_) reload();
}

void AutomationBox::reload() {
    version_ = proc_.songVersion();
    std::vector<std::pair<int, juce::String>> lanes;
    proc_.read([&](const mt::Song& s) {
        if (s.trackCount() == 0) return;
        track_ = juce::jlimit(0, s.trackCount() - 1, track_);
        pattern_ = juce::jlimit(0, int(s.patterns.size()) - 1, pattern_);
        const auto& tr = s.tracks[size_t(track_)];
        const auto& pat = s.patterns[size_t(pattern_)];
        len_ = pat.length;
        stepsPerBeat_ = s.stepsPerBeat;
        for (int k = 0; k < int(tr.autoParams.size()) && k < mt::kAutoLanes; ++k)
            lanes.emplace_back(k, "A" + juce::String(k + 1) + " " + util::utf8(s.laneLabel(track_, k)).toUpperCase() + (pat.curve(track_, k) ? "  ~" : ""));
        if (lane_ < 0 && !lanes.empty()) lane_ = lanes.front().first;
        if (lane_ >= int(tr.autoParams.size())) lane_ = lanes.empty() ? -1 : lanes.back().first;
        laneBound_ = lane_ >= 0 && !tr.autoParams[size_t(lane_)].empty();
        laneLabel_ = lane_ >= 0 ? util::utf8(s.laneLabel(track_, lane_)).toUpperCase() : juce::String();
        env_ = lane_ >= 0 && track_ < int(pat.curves.size()) ? pat.curves[size_t(track_)][size_t(lane_)] : mt::Envelope{};
        stepVals_.assign(size_t(len_), -1);
        if (lane_ >= 0 && track_ < int(pat.tracks.size()))
            for (int i = 0; i < len_ && i < int(pat.tracks[size_t(track_)].size()); ++i)
                stepVals_[size_t(i)] = pat.tracks[size_t(track_)][size_t(i)].au[size_t(lane_)];
    });
    laneBox_.clear(juce::dontSendNotification);
    for (auto& [k, label] : lanes) laneBox_.addItem(label, k + 1);
    if (lanes.empty()) laneBox_.setTextWhenNothingSelected("NO LANES: + LANE");
    else laneBox_.setSelectedId(lane_ + 1, juce::dontSendNotification);
    for (juce::Component* c : std::initializer_list<juce::Component*>{&undoBtn_, &tools_, &clear_, &apply_, &draw_, &line_, &editT_, &erase_})
        c->setEnabled(laneBound_);
    title_.setText("AUTOMATION  T" + juce::String(track_ + 1).paddedLeft('0', 2) + "  P" + juce::String(pattern_ + 1).paddedLeft('0', 2),
                   juce::dontSendNotification);
    repaint();
}

void AutomationBox::pushUndo() {
    undo_.push_back(env_);
    if (undo_.size() > 64) undo_.erase(undo_.begin());
}

void AutomationBox::undo() {
    if (undo_.empty()) { status("Nothing to undo in this curve"); return; }
    auto e = undo_.back();
    undo_.pop_back();
    const int t = track_, p = pattern_, k = lane_;
    proc_.edit([&](mt::Song& s) {
        if (p >= int(s.patterns.size()) || t >= s.trackCount() || k < 0) return;
        auto& pat = s.patterns[size_t(p)];
        pat.resize(s.trackCount(), pat.length);
        pat.curves[size_t(t)][size_t(k)] = e;
    });
    env_ = e;
    repaint();
}

void AutomationBox::commit(const mt::Envelope& eIn, const juce::String& what) {
    if (!laneBound_ || lane_ < 0) { status("Add or pick an automation lane first (+ LANE)"); return; }
    pushUndo();
    mt::Envelope e = eIn;
    e.clamp(float(len_));
    const int t = track_, p = pattern_, k = lane_;
    proc_.edit([&](mt::Song& s) {
        if (p >= int(s.patterns.size()) || t >= s.trackCount()) return;
        auto& pat = s.patterns[size_t(p)];
        pat.resize(s.trackCount(), pat.length);
        pat.curves[size_t(t)][size_t(k)] = e;
    });
    env_ = e;
    version_ = -1;
    reload();
    if (what.isNotEmpty()) status(what);
}

void AutomationBox::range(double& x0, double& x1) const {
    if (sel1_ > sel0_ + 1e-6) { x0 = sel0_; x1 = sel1_; }
    else { x0 = 0; x1 = len_; }
}

void AutomationBox::applyShape() {
    mt::ShapeOptions o;
    range(o.x0, o.x1);
    o.cycles = cycles_.getValue();
    o.amount = float(amount_.getValue());
    o.phase = phase_.getValue();
    o.lo = float(range_.getMinValue());
    o.hi = float(range_.getMaxValue());
    o.seed = seed_ = seed_ * 1664525u + 1013904223u;
    const auto sh = mt::Shape(juce::jlimit(0, int(mt::Shape::Count) - 1, shape_.getSelectedId() - 1));
    auto e = env_;
    // keep what comes after the range: a point at x1 with the old value (when there was a curve there)
    const bool tail = !e.empty() && o.x1 < len_ - 1e-6;
    const float after = e.at(o.x1);
    auto pts = mt::makeShape(sh, o);
    e.replace(o.x0, o.x1, pts);
    if (tail) e.pts.push_back({float(o.x1), after, 0.f, false});
    e.sort();
    commit(e, juce::String(mt::shapeName(sh)) + " over steps " + juce::String(o.x0, 2) + " - " + juce::String(o.x1, 2));
}

void AutomationBox::showToolsMenu() {
    double x0, x1;
    range(x0, x1);
    juce::Component::SafePointer<AutomationBox> sp(this);
    auto op = [sp](const juce::String& what, std::function<void(mt::Envelope&)> fn) {
        return [sp, what, fn] {
            if (!sp) return;
            auto e = sp->env_;
            fn(e);
            sp->commit(e, what);
        };
    };
    const double grid = kSnaps[juce::jlimit(0, 5, snap_.getSelectedId() - 1)];
    const double L = len_;
    juce::PopupMenu m;
    m.addSectionHeader(sel1_ > sel0_ ? "SELECTION " + juce::String(x0, 2) + " - " + juce::String(x1, 2) : juce::String("WHOLE CURVE"));
    const bool has = !env_.empty();
    m.addItem("Invert (upside down)", has, false, op("Inverted", [=](mt::Envelope& e) { mt::invert(e, x0, x1); }));
    m.addItem("Reverse (backwards in time)", has, false, op("Reversed", [=](mt::Envelope& e) { mt::reverse(e, x0, x1); }));
    m.addItem("Smooth", has, false, op("Smoothed", [=](mt::Envelope& e) { mt::smooth(e, x0, x1, 0.35f); }));
    m.addItem("Smooth more", has, false, op("Smoothed", [=](mt::Envelope& e) { mt::smooth(e, x0, x1, 1.f); }));
    m.addItem("Quantize to the snap grid", has && grid > 0, false, op("Quantized in time", [=](mt::Envelope& e) { mt::quantizeX(e, x0, x1, grid); }));
    m.addItem("Quantize values (8 levels)", has, false, op("Quantized to 8 levels", [=](mt::Envelope& e) { mt::quantizeY(e, x0, x1, 8); }));
    m.addItem("Randomize a little", has, false, op("Randomized", [=](mt::Envelope& e) { mt::randomize(e, x0, x1, 0.15f, uint32_t(juce::Random::getSystemRandom().nextInt())); }));
    m.addItem("Randomize a lot", has, false, op("Randomized", [=](mt::Envelope& e) { mt::randomize(e, x0, x1, 0.6f, uint32_t(juce::Random::getSystemRandom().nextInt())); }));
    m.addItem("Simplify (fewer points)", has, false, op("Simplified", [=](mt::Envelope& e) { mt::thin(e, x0, x1, 0.01f); }));
    m.addSeparator();
    m.addItem("Squash to the RANGE values", has, false,
              op("Scaled", [=, lo = float(range_.getMinValue()), hi = float(range_.getMaxValue())](mt::Envelope& e) { mt::scaleRange(e, x0, x1, lo, hi); }));
    m.addItem("Raise 10%", has, false, op("Raised", [=](mt::Envelope& e) { mt::offset(e, x0, x1, 0.1f); }));
    m.addItem("Lower 10%", has, false, op("Lowered", [=](mt::Envelope& e) { mt::offset(e, x0, x1, -0.1f); }));
    m.addSeparator();
    m.addItem("Shift right one step", has, false, op("Shifted", [=](mt::Envelope& e) { mt::shiftTime(e, 1, L); }));
    m.addItem("Shift left one step", has, false, op("Shifted", [=](mt::Envelope& e) { mt::shiftTime(e, -1, L); }));
    m.addItem("Twice as fast (selection, repeated)", has, false, op("Doubled", [=](mt::Envelope& e) {
        mt::stretch(e, x0, x1, 0.5);
        mt::repeatRange(e, x0, x0 + (x1 - x0) / 2, x1);
    }));
    m.addItem("Half as fast (stretch from the start)", has, false, op("Stretched", [=](mt::Envelope& e) { mt::stretch(e, x0, x1, 2.0); }));
    m.addItem("Repeat the selection to the end", has && sel1_ > sel0_, false, op("Repeated", [=](mt::Envelope& e) { mt::repeatRange(e, x0, x1, L); }));
    m.addSeparator();
    m.addItem("Copy", has, false, [sp, x0, x1] {
        if (!sp) return;
        sp->clip_ = {};
        for (const auto& p : sp->env_.pts)
            if (p.x >= x0 - 1e-6 && p.x <= x1 + 1e-6) sp->clip_.pts.push_back({float(p.x - x0), p.y, p.tension, p.hold});
        sp->clipLen_ = x1 - x0;
        sp->status("Copied " + juce::String(int(sp->clip_.pts.size())) + " points");
    });
    m.addItem("Paste at the selection start", !clip_.empty(), false, [sp, x0] {
        if (!sp) return;
        auto e = sp->env_;
        std::vector<mt::CurvePoint> pts;
        for (auto p : sp->clip_.pts) { p.x = float(p.x + x0); pts.push_back(p); }
        e.replace(x0, x0 + sp->clipLen_, pts);
        sp->commit(e, "Pasted");
    });
    m.addSeparator();
    m.addItem("Bake into the lane's step values (and remove the curve)", has, false, [sp] {
        if (!sp) return;
        const auto v = mt::bakeToSteps(sp->env_, sp->len_);
        const int t = sp->track_, p = sp->pattern_, k = sp->lane_;
        sp->pushUndo();
        sp->proc_.edit([&](mt::Song& s) {
            if (p >= int(s.patterns.size()) || t >= s.trackCount()) return;
            auto& pat = s.patterns[size_t(p)];
            for (int i = 0; i < pat.length && i < int(v.size()); ++i) pat.at(t, i).au[size_t(k)] = int16_t(v[size_t(i)]);
            pat.resize(s.trackCount(), pat.length);
            pat.curves[size_t(t)][size_t(k)] = mt::Envelope{};
        });
        sp->status("Baked into steps: one value per step, the curve is gone");
        sp->version_ = -1;
        sp->reload();
    });
    m.addItem("Make a curve from the lane's step values", true, false, [sp] {
        if (!sp) return;
        auto e = mt::fromSteps(sp->stepVals_);
        if (e.empty()) { sp->status("The lane has no step values in this pattern"); return; }
        sp->commit(e, "Curve made from the step values");
    });
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&tools_));
}

void AutomationBox::showAddLaneMenu() {
    juce::PopupMenu m;
    juce::Component::SafePointer<AutomationBox> sp(this);
    const int t = track_;
    auto add = [sp, t](const std::string& id) {
        if (!sp) return;
        const int lane = sp->proc_.addAutoLane(t, id);
        if (lane < 0) { sp->status("A track has at most 8 automation lanes"); return; }
        sp->lane_ = lane;
        sp->version_ = -1;
        sp->reload();
        sp->status("Lane A" + juce::String(lane + 1) + " added: draw its curve here");
    };
    proc_.read([&](const mt::Song& s) {
        if (t >= s.trackCount()) return;
        const auto& tr = s.tracks[size_t(t)];
        auto bound = [&](const std::string& id) { return std::find(tr.autoParams.begin(), tr.autoParams.end(), id) != tr.autoParams.end(); };
        if (tr.ext.enabled) {
            for (int i = 0; i < int(tr.ext.params.size()); ++i) {
                const auto id = mt::extParamId(i);
                m.addItem(util::utf8(tr.ext.params[size_t(i)].name).toUpperCase(), !bound(id), bound(id), [add, id] { add(id); });
            }
            if (tr.ext.params.empty()) m.addItem("(add the instrument's parameters in the side panel first)", false, false, nullptr);
            return;
        }
        const auto& snd = s.trackSound(t);
        const auto* spec = snd.isSynthEngine() ? syn::engine(snd.engine) : nullptr;
        if (!spec) { m.addItem("(this track's sound has no parameters)", false, false, nullptr); return; }
        std::vector<bool> placed(spec->params.size(), false);
        auto item = [&](juce::PopupMenu& sub, int i) {
            const auto& p = spec->params[size_t(i)];
            if (p.kind != 'k') return;
            sub.addItem(util::utf8(p.label).toUpperCase(), !bound(p.id), bound(p.id), [add, id = p.id] { add(id); });
        };
        for (const auto& g : spec->groups) {
            juce::PopupMenu sub;
            for (int i : g.params)
                if (i >= 0 && i < int(spec->params.size()) && !placed[size_t(i)]) { placed[size_t(i)] = true; item(sub, i); }
            if (sub.getNumItems() > 0) m.addSubMenu(util::utf8(g.label).toUpperCase(), sub);
        }
        juce::PopupMenu rest;
        for (int i = 0; i < int(spec->params.size()); ++i)
            if (!placed[size_t(i)]) item(rest, i);
        if (rest.getNumItems() > 0) m.addSubMenu("MORE", rest);
    });
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&addLane_));
}

// ---- geometry --------------------------------------------------------------------------------------------------------
double AutomationBox::xToStep(float px) const {
    const auto c = canvas();
    return juce::jlimit(0.0, double(len_), double(px - c.getX()) / juce::jmax(1.f, c.getWidth()) * len_);
}
float AutomationBox::stepToX(double s) const {
    const auto c = canvas();
    return c.getX() + float(s / juce::jmax(1, len_)) * c.getWidth();
}
float AutomationBox::yToVal(float py) const {
    const auto c = canvas();
    return juce::jlimit(0.f, 1.f, (c.getBottom() - py) / juce::jmax(1.f, c.getHeight()));
}
float AutomationBox::valToY(double v) const {
    const auto c = canvas();
    return c.getBottom() - float(v) * c.getHeight();
}
double AutomationBox::snapX(double x) const {
    const double g = kSnaps[juce::jlimit(0, 5, snap_.getSelectedId() - 1)];
    const double gg = g == 4 ? double(stepsPerBeat_) : g;
    return gg > 0 ? std::round(x / gg) * gg : x;
}
int AutomationBox::hitPoint(juce::Point<float> p) const {
    int best = -1;
    float bd = 7.f;
    for (int i = 0; i < int(env_.pts.size()); ++i) {
        const float d = p.getDistanceFrom({stepToX(env_.pts[size_t(i)].x), valToY(env_.pts[size_t(i)].y)});
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

// ---- mouse ---------------------------------------------------------------------------------------------------------
void AutomationBox::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    if (!canvas_.contains(e.getPosition()) || !laneBound_) {
        if (!laneBound_ && canvas_.contains(e.getPosition())) status("Add or pick an automation lane first (+ LANE)");
        return;
    }
    const auto p = e.position;
    const double x = xToStep(p.x);
    if (e.mods.isShiftDown()) { selecting_ = true; sel0_ = sel1_ = snapX(x); repaint(); return; }
    if (e.mods.isPopupMenu()) {
        const int hit = hitPoint(p);
        if (hit < 0) { sel0_ = sel1_ = 0; repaint(); return; }
        juce::PopupMenu m;
        juce::Component::SafePointer<AutomationBox> sp(this);
        const auto pt = env_.pts[size_t(hit)];
        m.addItem("Delete point", [sp, hit] { if (!sp) return; auto en = sp->env_; en.pts.erase(en.pts.begin() + hit); sp->commit(en, "Point deleted"); });
        m.addItem("Hold (step) to the next point", true, pt.hold, [sp, hit] { if (!sp) return; auto en = sp->env_; en.pts[size_t(hit)].hold = !en.pts[size_t(hit)].hold; sp->commit(en, {}); });
        m.addItem("Straighten the line after it", pt.tension != 0, false, [sp, hit] { if (!sp) return; auto en = sp->env_; en.pts[size_t(hit)].tension = 0; sp->commit(en, {}); });
        m.showMenuAsync(juce::PopupMenu::Options().withMousePosition());
        return;
    }
    base_ = env_;
    dragging_ = true;
    switch (tool_) {
        case Draw: stroke_ = {{float(x), yToVal(p.y)}}; break;
        case Line: lineStart_ = {float(snapX(x)), yToVal(p.y)}; break;
        case Edit: {
            const int hit = hitPoint(p);
            if (hit >= 0 && !(e.mods.isAltDown() || e.mods.isCommandDown())) { dragIdx_ = hit; break; }
            if (e.mods.isAltDown() || e.mods.isCommandDown()) {
                // bend the segment under the mouse
                for (int i = 0; i + 1 < int(env_.pts.size()); ++i)
                    if (env_.pts[size_t(i)].x <= x && env_.pts[size_t(i + 1)].x >= x && !env_.pts[size_t(i)].hold) bendIdx_ = i;
                if (bendIdx_ >= 0) { bending_ = true; bendStartY_ = p.y; bendStartT_ = env_.pts[size_t(bendIdx_)].tension; }
            }
            break;
        }
        case Erase: stroke_ = {{float(x), 0.f}}; break;
    }
    mouseDrag(e);
}

void AutomationBox::mouseDrag(const juce::MouseEvent& e) {
    const auto p = e.position;
    const double x = xToStep(p.x);
    const float y = yToVal(p.y);
    hover_ = p;
    if (selecting_) {
        const double a = snapX(xToStep(e.mouseDownPosition.x)), b = snapX(x);
        sel0_ = juce::jmin(a, b);
        sel1_ = juce::jmax(a, b);
        repaint();
        return;
    }
    if (!dragging_) return;
    env_ = base_;
    const bool hadCurve = !base_.empty();
    switch (tool_) {
        case Draw: {
            stroke_.push_back({float(x), y});
            const double g = kSnaps[juce::jlimit(0, 5, snap_.getSelectedId() - 1)];
            const double grid = g == 4 ? double(stepsPerBeat_) : g;
            double lo = 1e9, hi = -1e9;
            for (auto& s : stroke_) { lo = juce::jmin(lo, double(s.x)); hi = juce::jmax(hi, double(s.x)); }
            std::vector<mt::CurvePoint> pts;
            double end;
            if (grid > 0) {
                // one held value per grid cell: the last one drawn in it
                const int c0 = int(std::floor(lo / grid)), c1 = int(std::floor(juce::jmin(hi, double(len_) - 1e-6) / grid));
                std::map<int, float> cells;
                for (auto& s : stroke_) cells[int(std::floor(juce::jmin(double(s.x), double(len_) - 1e-6) / grid))] = s.y;
                for (int c = c0; c <= c1; ++c) {
                    // fill cells the mouse skipped from their neighbours
                    auto it = cells.lower_bound(c);
                    const float v = it != cells.end() ? it->second : cells.rbegin()->second;
                    pts.push_back({float(c * grid), v, 0.f, true});
                }
                lo = c0 * grid;
                end = juce::jmin(double(len_), (c1 + 1) * grid);
            } else {
                auto st = stroke_;
                std::stable_sort(st.begin(), st.end(), [](auto& a, auto& b) { return a.x < b.x; });
                for (auto& s : st)
                    if (pts.empty() || s.x - pts.back().x > 0.02f) pts.push_back({s.x, s.y, 0.f, false});
                end = hi;
            }
            const float after = base_.at(end);
            env_.replace(lo, end - 1e-4, pts);
            if (hadCurve && end < len_ - 1e-6) env_.pts.push_back({float(end), after, 0.f, false});
            else if (!hadCurve && grid > 0 && end < len_ - 1e-6) env_.pts.push_back({float(end), pts.back().y, 0.f, false});
            env_.sort();
            break;
        }
        case Line: {
            const double x2 = snapX(x);
            const double a = juce::jmin(double(lineStart_.x), x2), b = juce::jmax(double(lineStart_.x), x2);
            const float ya = lineStart_.x <= x2 ? lineStart_.y : y, yb = lineStart_.x <= x2 ? y : lineStart_.y;
            const float after = base_.at(b);
            std::vector<mt::CurvePoint> pts{{float(a), ya, 0.f, false}, {float(b), yb, 0.f, false}};
            env_.replace(a, b, pts);
            if (hadCurve && b < len_ - 1e-6) env_.pts.push_back({float(b), after, 0.f, false});
            env_.sort();
            break;
        }
        case Edit: {
            if (dragIdx_ >= 0 && dragIdx_ < int(env_.pts.size())) {
                const double lo = dragIdx_ > 0 ? env_.pts[size_t(dragIdx_ - 1)].x : 0.0;
                const double hi = dragIdx_ + 1 < int(env_.pts.size()) ? env_.pts[size_t(dragIdx_ + 1)].x : double(len_);
                env_.pts[size_t(dragIdx_)].x = float(juce::jlimit(lo, hi, snapX(x)));
                env_.pts[size_t(dragIdx_)].y = y;
            } else if (bending_ && bendIdx_ >= 0 && bendIdx_ < int(env_.pts.size())) {
                const auto& a = env_.pts[size_t(bendIdx_)];
                const auto& b = env_.pts[size_t(juce::jmin(bendIdx_ + 1, int(env_.pts.size()) - 1))];
                const float dir = b.y >= a.y ? 1.f : -1.f;  // dragging down bends a rising line late
                env_.pts[size_t(bendIdx_)].tension = juce::jlimit(-1.f, 1.f, bendStartT_ + dir * (p.y - bendStartY_) / 80.f);
            }
            break;
        }
        case Erase: {
            stroke_.push_back({float(x), 0.f});
            double lo = 1e9, hi = -1e9;
            for (auto& s : stroke_) { lo = juce::jmin(lo, double(s.x)); hi = juce::jmax(hi, double(s.x)); }
            env_.erase(lo, hi);
            break;
        }
    }
    repaint();
}

void AutomationBox::mouseUp(const juce::MouseEvent&) {
    if (selecting_) {
        selecting_ = false;
        if (sel1_ - sel0_ < 1e-6) sel0_ = sel1_ = 0;
        else status("Selected steps " + juce::String(sel0_, 2) + " - " + juce::String(sel1_, 2) + ": APPLY and TOOLS act on it (Esc clears)");
        repaint();
        return;
    }
    if (!dragging_) return;
    dragging_ = false;
    bending_ = false;
    dragIdx_ = bendIdx_ = -1;
    auto e = env_;
    env_ = base_;  // commit() pushes the state before the drag for undo
    if (tool_ == Draw && kSnaps[juce::jlimit(0, 5, snap_.getSelectedId() - 1)] == 0) mt::thin(e, 0, len_, 0.004f);
    commit(e, {});
    stroke_.clear();
}

void AutomationBox::mouseDoubleClick(const juce::MouseEvent& e) {
    if (!laneBound_ || !canvas_.contains(e.getPosition()) || tool_ != Edit) return;
    if (hitPoint(e.position) >= 0) return;
    auto en = env_;
    en.add({float(snapX(xToStep(e.position.x))), yToVal(e.position.y), 0.f, false});
    commit(en, "Point added");
}

void AutomationBox::mouseMove(const juce::MouseEvent& e) {
    hover_ = canvas_.contains(e.getPosition()) ? e.position : juce::Point<float>{-1, -1};
    repaint();
}
void AutomationBox::mouseExit(const juce::MouseEvent&) {
    hover_ = {-1, -1};
    repaint();
}

bool AutomationBox::keyPressed(const juce::KeyPress& k) {
    if (k == juce::KeyPress::escapeKey) { sel0_ = sel1_ = 0; repaint(); return true; }
    if (k.getModifiers().isCommandDown() && k.getKeyCode() == 'Z') { undo(); return true; }
    if ((k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) && sel1_ > sel0_) {
        auto e = env_;
        e.erase(sel0_, sel1_);
        commit(e, "Points in the selection removed");
        return true;
    }
    return false;
}

// ---- drawing -------------------------------------------------------------------------------------------------------
void AutomationBox::paint(juce::Graphics& g) {
    g.fillAll(theme::panel);
    g.setColour(theme::line);
    g.fillRect(0, 0, getWidth(), 1);
    const auto c = canvas();
    g.setColour(theme::bg);
    g.fillRect(c);
    // grid: steps, beats, bars
    for (int i = 0; i <= len_; ++i) {
        const float x = stepToX(i);
        const bool bar = i % (stepsPerBeat_ * 4) == 0, beat = i % stepsPerBeat_ == 0;
        g.setColour(theme::line.brighter(bar ? 0.6f : beat ? 0.25f : 0.f).withAlpha(bar || beat ? 1.f : 0.5f));
        g.drawVerticalLine(juce::roundToInt(x), c.getY(), c.getBottom());
        if (beat && len_ <= 64) {
            g.setFont(theme::mono(10.f));
            g.setColour(theme::dim);
            g.drawText(juce::String(i), juce::Rectangle<float>(x + 2, c.getY() + 1, 30, 11), juce::Justification::left);
        }
    }
    for (float v : {0.25f, 0.5f, 0.75f}) {
        g.setColour(theme::line.withAlpha(0.6f));
        g.drawHorizontalLine(juce::roundToInt(valToY(v)), c.getX(), c.getRight());
    }
    // selection
    if (sel1_ > sel0_) {
        g.setColour(theme::autoLane.withAlpha(0.12f));
        g.fillRect(juce::Rectangle<float>(stepToX(sel0_), c.getY(), stepToX(sel1_) - stepToX(sel0_), c.getHeight()));
    }
    if (!laneBound_) {
        g.setColour(theme::dim);
        g.setFont(theme::ui(13.f));
        g.drawText("This track has no automation lane here yet. + LANE adds one for any knob of its sound (or its external instrument's parameters).",
                   c.reduced(12), juce::Justification::centred, true);
        return;
    }
    // the lane's step values (they play when there's no curve)
    for (int i = 0; i < len_ && i < int(stepVals_.size()); ++i) {
        if (stepVals_[size_t(i)] < 0) continue;
        const float x0 = stepToX(i) + 1, x1 = stepToX(i + 1) - 1, y = valToY(stepVals_[size_t(i)] / 127.0);
        g.setColour(theme::autoLane.withAlpha(env_.empty() ? 0.45f : 0.12f));
        g.fillRect(juce::Rectangle<float>(x0, y, juce::jmax(1.f, x1 - x0), c.getBottom() - y));
    }
    if (env_.empty()) {
        g.setColour(theme::dim);
        g.setFont(theme::ui(12.f));
        g.drawText("No curve on " + laneLabel_ + " in this pattern" + (std::any_of(stepVals_.begin(), stepVals_.end(), [](int v) { return v >= 0; })
                                                                        ? juce::String(": its step values (bars) play. ")
                                                                        : juce::String(". ")) +
                       "Draw one, or pick a SHAPE and press APPLY.",
                   c.reduced(10), juce::Justification::centredTop, true);
    } else {
        juce::Path path, fill;
        const int w = juce::roundToInt(c.getWidth());
        for (int px = 0; px <= w; ++px) {
            const double s = double(px) / juce::jmax(1, w) * len_;
            const float y = valToY(env_.at(s));
            const float x = c.getX() + float(px);
            if (px == 0) { path.startNewSubPath(x, y); fill.startNewSubPath(x, c.getBottom()); }
            else path.lineTo(x, y);
            fill.lineTo(x, y);
        }
        fill.lineTo(c.getRight(), c.getBottom());
        fill.closeSubPath();
        g.setColour(theme::autoLane.withAlpha(0.18f));
        g.fillPath(fill);
        g.setColour(theme::autoLane);
        g.strokePath(path, juce::PathStrokeType(1.6f));
        if (tool_ == Edit || env_.pts.size() <= 200)
            for (int i = 0; i < int(env_.pts.size()); ++i) {
                const auto& p = env_.pts[size_t(i)];
                const auto r = juce::Rectangle<float>(5, 5).withCentre({stepToX(p.x), valToY(p.y)});
                g.setColour(i == dragIdx_ ? juce::Colours::white : p.hold ? theme::warn : theme::autoLane.brighter(0.4f));
                g.fillRect(r);
            }
    }
    // playhead
    if (playStep_ >= 0) {
        g.setColour(theme::accent.withAlpha(0.7f));
        g.fillRect(juce::Rectangle<float>(stepToX(playStep_), c.getY(), 2.f, c.getHeight()));
    }
    // readout
    if (hover_.x >= 0) {
        const double s = xToStep(hover_.x);
        const float v = env_.empty() ? yToVal(hover_.y) : env_.at(s);
        g.setColour(theme::text);
        g.setFont(theme::mono(11.f));
        g.drawText("STEP " + juce::String(s, 2) + "  " + laneLabel_ + " " + juce::String(juce::roundToInt(v * 127)).paddedLeft('0', 3),
                   juce::Rectangle<float>(c.getRight() - 260, c.getY() + 2, 254, 13), juce::Justification::right);
    }
    g.setColour(theme::line);
    g.drawRect(c);
}

void AutomationBox::resized() {
    auto r = getLocalBounds().reduced(6, 4);
    r.removeFromTop(1);
    auto row1 = r.removeFromTop(22);
    r.removeFromTop(3);
    auto row2 = r.removeFromTop(22);
    r.removeFromTop(4);
    canvas_ = r;
    title_.setBounds(row1.removeFromLeft(150));
    laneBox_.setBounds(row1.removeFromLeft(190));
    row1.removeFromLeft(4);
    addLane_.setBounds(row1.removeFromLeft(58));
    row1.removeFromLeft(10);
    for (auto* b : {&draw_, &line_, &editT_, &erase_}) b->setBounds(row1.removeFromLeft(50));
    row1.removeFromLeft(6);
    snap_.setBounds(row1.removeFromLeft(124));
    clear_.setBounds(row1.removeFromRight(54));
    row1.removeFromRight(4);
    tools_.setBounds(row1.removeFromRight(60));
    row1.removeFromRight(4);
    undoBtn_.setBounds(row1.removeFromRight(52));

    shape_.setBounds(row2.removeFromLeft(150));
    apply_.setBounds(row2.removeFromRight(70));
    row2.removeFromRight(6);
    const int each = row2.getWidth() / 4;
    auto cell = [&](juce::Label& l, juce::Component& s) {
        auto a = row2.removeFromLeft(each);
        l.setBounds(a.removeFromLeft(56));
        s.setBounds(a.reduced(2, 0));
    };
    cell(cyclesL_, cycles_);
    cell(amountL_, amount_);
    cell(phaseL_, phase_);
    cell(rangeL_, range_);
}
