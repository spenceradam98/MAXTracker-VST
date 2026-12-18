#include "PatternGrid.h"

#include "FxInfo.h"
#include "Theme.h"
#include "Util.h"

namespace syn = maxdesk::synth;

std::vector<PatternGrid::ClipTrack> PatternGrid::clip_;
std::optional<mt::Track> PatternGrid::trackClip_;

namespace {
// The app's QWERTY piano (lib/trackerUtils.js QWERTY_LOWER / QWERTY_UPPER), plus the usual tracker extensions.
int semitoneForKey(juce::juce_wchar c) {
    switch (juce::CharacterFunctions::toLowerCase(c)) {
        case 'z': return 0;  case 's': return 1;  case 'x': return 2;  case 'd': return 3;  case 'c': return 4;
        case 'v': return 5;  case 'g': return 6;  case 'b': return 7;  case 'h': return 8;  case 'n': return 9;
        case 'j': return 10; case 'm': return 11; case ',': return 12; case 'l': return 13; case '.': return 14;
        case ';': return 15; case '/': return 16;
        case 'q': return 12; case '2': return 13; case 'w': return 14; case '3': return 15; case 'e': return 16;
        case 'r': return 17; case '5': return 18; case 't': return 19; case '6': return 20; case 'y': return 21;
        case '7': return 22; case 'u': return 23; case 'i': return 24; case '9': return 25; case 'o': return 26;
        case '0': return 27; case 'p': return 28;
        default: return -1;
    }
}
const int kFieldChar[7] = {0, 4, 7, 11, 13, 17, 19};
const int kFieldLen[7] = {3, 2, 3, 2, 3, 2, 3};

using F = PatternGrid::Field;
bool isAuto(int f) { return f >= F::Au0 && f < F::NumFields; }
int fieldMax(int f) { return f == F::Ins ? 48 : 127; }
// what can be pasted into what: note, instrument, FX command, or a 0..127 value
int fieldKind(int f) {
    if (f == F::Note) return 0;
    if (f == F::Ins) return 1;
    if (f == F::Fx1 || f == F::Fx2) return 2;
    return 3;
}
int getNum(const mt::Step& s, int f) {
    switch (f) {
        case F::Vol: return s.vol;
        case F::Fv1: return s.fv1;
        case F::Fv2: return s.fv2;
        case F::Ins: return s.inst;
        default: return isAuto(f) ? s.au[size_t(f - F::Au0)] : -1;
    }
}
void setNum(mt::Step& s, int f, int v) {
    const auto x = int16_t(v < 0 ? -1 : juce::jlimit(0, fieldMax(f), v));
    switch (f) {
        case F::Vol: s.vol = x; break;
        case F::Fv1: s.fv1 = x; break;
        case F::Fv2: s.fv2 = x; break;
        case F::Ins: s.inst = int16_t(v >= 1 ? juce::jlimit(1, 48, v) : -1); break;
        default: if (isAuto(f)) s.au[size_t(f - F::Au0)] = x; break;
    }
}
void clearOne(mt::Step& s, int f) {
    switch (f) {
        case F::Note: s.note = mt::kNoteEmpty; s.chordN = 0; s.chordSym.clear(); s.drums.fill(0); break;
        case F::Fx1: s.fx1[0] = s.fx1[1] = 0; break;
        case F::Fx2: s.fx2[0] = s.fx2[1] = 0; break;
        default: setNum(s, f, -1); break;
    }
}
void copyOne(mt::Step& d, const mt::Step& s, int fd, int fs) {
    if (fieldKind(fd) != fieldKind(fs)) return;
    switch (fieldKind(fd)) {
        case 0: d.note = s.note; d.chord = s.chord; d.chordN = s.chordN; d.chordSym = s.chordSym; d.drums = s.drums; break;
        case 1: d.inst = s.inst; break;
        case 2: {
            const char* src = fs == F::Fx1 ? s.fx1 : s.fx2;
            char* dst = fd == F::Fx1 ? d.fx1 : d.fx2;
            dst[0] = src[0]; dst[1] = src[1]; dst[2] = 0;
            break;
        }
        default: setNum(d, fd, getNum(s, fs)); break;
    }
}
const char* fxOf(const mt::Step& s, int f) { return f == F::Fx1 || f == F::Fv1 ? s.fx1 : s.fx2; }
int fxValOf(const mt::Step& s, int f) { return f == F::Fx1 || f == F::Fv1 ? s.fv1 : s.fv2; }

juce::String num(int v, int width) {
    if (v < 0) return juce::String::repeatedString(".", width);
    return juce::String(v).paddedLeft('0', width);
}
juce::String laneName(int f) {
    switch (f) {
        case F::Note: return "NOTE";
        case F::Ins: return "INS";
        case F::Vol: return "VOL";
        case F::Fx1: case F::Fv1: return "FX1";
        case F::Fx2: case F::Fv2: return "FX2";
        default: return "A" + juce::String(f - F::Au0 + 1);
    }
}
}  // namespace

PatternGrid::PatternGrid(MaxTrackerProcessor& p) : proc_(p) {
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
    juce::GlyphArrangement ga;
    ga.addLineOfText(theme::mono(13.f), "0000000000", 0, 0);
    charW_ = juce::jmax(6.f, ga.getBoundingBox(0, -1, true).getWidth() / 10.f);
    refresh();
}

// ---- layout ----------------------------------------------------------------------------------------------------------
std::vector<int> PatternGrid::fieldsOf(int t) const {
    std::vector<int> f{Note, Ins, Vol, Fx1, Fv1};
    if (showFx2) { f.push_back(Fx2); f.push_back(Fv2); }
    for (int k = 0; k < laneCount(t); ++k) f.push_back(Au0 + k);
    return f;
}
bool PatternGrid::hasField(int t, int f) const { return fieldIndex(t, f) >= 0; }
int PatternGrid::fieldIndex(int t, int f) const {
    const auto fs = fieldsOf(t);
    for (size_t i = 0; i < fs.size(); ++i)
        if (fs[i] == f) return int(i);
    return -1;
}
int PatternGrid::fieldChar(int f) const { return f < Au0 ? kFieldChar[f] : baseEnd() + 1 + 4 * (f - Au0); }
int PatternGrid::fieldLen(int f) { return f < Au0 ? kFieldLen[f] : 3; }

float PatternGrid::trackX(int t) const {
    float x = float(rowNumW());
    for (int i = firstTrack_; i < t; ++i) x += charW_ * float(trackChars(i));
    return x;
}

int PatternGrid::visibleTracks() const {
    const float w = float(getWidth() - rowNumW());
    float x = 0;
    int n = 0;
    for (int t = firstTrack_; t < int(tracks_.size()); ++t) {
        x += charW_ * float(trackChars(t));
        if (x > w && n > 0) break;
        ++n;
    }
    return juce::jmax(1, n);
}

juce::Rectangle<int> PatternGrid::fieldRect(int track, int field, int row) const {
    const float x0 = trackX(track) + charW_ * 0.5f;
    const int x = int(x0 + charW_ * float(fieldChar(field)));
    const int y = headerH() + (row - firstRow_) * rowH();
    return {x - 1, y, int(charW_ * float(fieldLen(field))) + 2, rowH()};
}

int PatternGrid::trackAt(int x) const {
    if (x < rowNumW()) return -1;
    float tx = float(rowNumW());
    for (int t = firstTrack_; t < int(tracks_.size()); ++t) {
        const float w = charW_ * float(trackChars(t));
        if (float(x) < tx + w) return t;
        tx += w;
    }
    return -1;
}

int PatternGrid::fieldAt(int t, int x) const {
    const float inTrack = float(x) - trackX(t) - charW_ * 0.5f;
    const int ch = int(std::floor(inTrack / charW_));
    int f = Note;
    for (int fi : fieldsOf(t))
        if (ch >= fieldChar(fi) - 1) f = fi;
    return f;
}

bool PatternGrid::hitTest(juce::Point<int> p, Cursor& out) const {
    if (p.x < rowNumW() || p.y < headerH()) return false;
    const int t = trackAt(p.x);
    if (t < 0) return false;
    out.track = t;
    out.field = fieldAt(t, p.x);
    out.row = juce::jlimit(0, juce::jmax(0, pat_.length - 1), firstRow_ + (p.y - headerH()) / rowH());
    return true;
}

// ---- data ------------------------------------------------------------------------------------------------------------
void PatternGrid::refresh() {
    const auto& seq = proc_.sequencer();
    const int playPat = seq.playPattern.load(), playStep = seq.playStep.load();
    const bool playing = playPat >= 0;
    int want = proc_.patternParam()->get() - 1;
    if (followPlay && playing && proc_.songModeParam()->get()) want = playPat;
    const int ver = proc_.songVersion();
    if (ver != version_ || want != patIndex_) {
        proc_.read([&](const mt::Song& s) {
            patCount_ = int(s.patterns.size());
            const int pi = juce::jlimit(0, juce::jmax(0, patCount_ - 1), want);
            if (pi != patIndex_) { undo_.clear(); redo_.clear(); }
            patIndex_ = pi;
            pat_ = s.patterns[size_t(pi)];
            tracks_.clear();
            for (int t = 0; t < s.trackCount(); ++t) {
                const auto& tr = s.tracks[size_t(t)];
                TrackInfo ti;
                ti.name = util::utf8(tr.name);
                ti.colour = juce::Colour(tr.colour);
                ti.mute = tr.mute;
                ti.solo = tr.solo;
                ti.defaultInst = tr.defaultInst;
                const auto& snd = s.trackSound(t);
                ti.sound = (tr.defaultInst >= 1 ? juce::String(tr.defaultInst).paddedLeft('0', 2) + " " : juce::String()) + util::soundLabel(snd);
                const auto* spec = !tr.ext.enabled && snd.isSynthEngine() ? syn::engine(snd.engine) : nullptr;
                if (spec) ti.engine = snd.engine;
                ti.ext = tr.ext.enabled;
                if (ti.ext) {
                    ti.sound = "EXT > " + (tr.ext.fxName.empty() ? juce::String("NEXT PLUG-IN") : util::utf8(tr.ext.fxName).toUpperCase()) +
                               " (CH " + juce::String(tr.midiChannel) + ")";
                    for (const auto& ep : tr.ext.params) ti.extNames.push_back(ep.name);
                }
                for (size_t k = 0; k < tr.autoParams.size() && k < size_t(mt::kAutoLanes); ++k) {
                    Lane l;
                    l.id = tr.autoParams[k];
                    l.param = spec ? spec->index(l.id) : -1;
                    const auto host = "Reaper parameter T" + juce::String(t + 1).paddedLeft('0', 2) + " A" + juce::String(int(k) + 1);
                    if (l.param >= 0) {
                        const auto& p = spec->params[size_t(l.param)];
                        l.label = util::utf8(p.label).toUpperCase();
                        l.tip = "A" + juce::String(int(k) + 1) + ": " + l.label + " on " + util::engineLabel(snd.engine) +
                                (tr.defaultInst >= 1 ? " (slot " + juce::String(tr.defaultInst).paddedLeft('0', 2) + ")" : juce::String(" (track sound)")) +
                                ". Values 000-127 sweep its range. Also " + host + ". Right-click for more.";
                    } else if (const int ei = mt::extParamIndex(l.id); ei >= 0 && tr.ext.enabled) {
                        l.label = util::utf8(s.laneLabel(t, int(k))).toUpperCase();
                        const auto& ep = ei < int(tr.ext.params.size()) ? tr.ext.params[size_t(ei)] : mt::ExtParam{};
                        l.tip = "A" + juce::String(int(k) + 1) + ": " + l.label + " on " + util::utf8(tr.ext.fxName.empty() ? "the next plug-in" : tr.ext.fxName) +
                                " (" + mt::extKindName(ep.kind) + (ep.kind == mt::ExtParam::CC || ep.kind == mt::ExtParam::CC14 || ep.kind == mt::ExtParam::NRPN
                                                                      ? " " + juce::String(ep.number) : juce::String()) +
                                " on channel " + juce::String(tr.midiChannel) + "). Values 000-127 sweep it. Also " + host + ".";
                    } else {
                        l.label = l.id.empty() ? juce::String("--") : util::utf8(l.id).toUpperCase();
                        l.tip = "A" + juce::String(int(k) + 1) + ": " + (l.id.empty() ? juce::String("no parameter") : l.label + " is not a parameter of this sound") +
                                ". Right-click the lane name to pick one.";
                    }
                    if (pat_.curve(t, int(k))) {
                        l.label << "~";
                        l.tip << " A curve plays on this lane in this pattern (AUTOMATION box); its step values are ignored.";
                    }
                    ti.lanes.push_back(l);
                }
                tracks_.push_back(ti);
            }
        });
        version_ = ver;
        cur_.track = juce::jlimit(0, juce::jmax(0, int(tracks_.size()) - 1), cur_.track);
        cur_.row = juce::jlimit(0, juce::jmax(0, pat_.length - 1), cur_.row);
        if (!hasField(cur_.track, cur_.field)) cur_.field = fieldsOf(cur_.track).back();
        if (!hasField(anchor_.track, anchor_.field) || anchor_.track >= int(tracks_.size())) hasSel_ = false;
        ensureVisible();
        repaint();
    }
    const int pr = playing && playPat == patIndex_ ? playStep : -1;
    if (pr != playRow_) {
        playRow_ = pr;
        if (followPlay && pr >= 0 && (pr < firstRow_ || pr >= firstRow_ + visibleRows()))
            firstRow_ = juce::jlimit(0, juce::jmax(0, pat_.length - visibleRows()), pr);
        repaint();
    }
}

void PatternGrid::showPattern(int index) {
    clearTyped();
    hasSel_ = false;
    proc_.patternParam()->setValueNotifyingHost(proc_.patternParam()->convertTo0to1(float(index + 1)));
    refresh();
}

// ---- painting --------------------------------------------------------------------------------------------------------
void PatternGrid::paint(juce::Graphics& g) {
    g.fillAll(theme::bg);
    const auto mono = theme::mono(13.f);
    const int vr = visibleRows(), vt = visibleTracks();

    // row numbers + row shading
    for (int i = 0; i <= vr; ++i) {
        const int row = firstRow_ + i;
        if (row >= pat_.length) break;
        const int y = headerH() + i * rowH();
        if (row % 16 == 0) g.setColour(theme::panel2.brighter(0.04f));
        else if (row % 4 == 0) g.setColour(theme::panel);
        else g.setColour(theme::bg);
        g.fillRect(0, y, getWidth(), rowH());
        if (row == playRow_) {
            g.setColour(theme::accent.withAlpha(0.22f));
            g.fillRect(0, y, getWidth(), rowH());
        }
        if (row == cur_.row) {
            g.setColour(juce::Colours::white.withAlpha(0.05f));
            g.fillRect(0, y, getWidth(), rowH());
        }
        g.setFont(mono);
        g.setColour(row % 4 == 0 ? theme::text : theme::dim);
        g.drawText(juce::String(row).paddedLeft('0', 3), 2, y, rowNumW() - 4, rowH(), juce::Justification::centredRight);
    }

    for (int ti = 0; ti < vt; ++ti) {
        const int t = firstTrack_ + ti;
        if (t >= int(tracks_.size())) break;
        const auto& info = tracks_[size_t(t)];
        const int x = int(trackX(t));
        const int w = int(charW_ * float(trackChars(t)));
        const auto fields = fieldsOf(t);
        const mt::Step* curStep = pat_.get(t, cur_.row);

        // header: name, sound, M / S
        auto hdr = juce::Rectangle<int>(x, 0, w - 2, headerH() - 2);
        const bool wholeTrackSel = hasSel_ && inSelection(t, fields.front(), 0) && inSelection(t, fields.back(), pat_.length - 1) &&
                                   selection().r0 == 0 && selection().r1 == pat_.length - 1;
        g.setColour(t == cur_.track ? theme::panel2.brighter(0.08f) : theme::panel);
        g.fillRect(hdr);
        if (wholeTrackSel) {
            g.setColour(theme::accent.withAlpha(0.14f));
            g.fillRect(hdr);
        }
        g.setColour(info.colour);
        g.fillRect(hdr.removeFromTop(3));
        auto top = hdr.removeFromTop(laneRowY() - 3);
        auto ms = top.removeFromRight(40).reduced(2, 6);
        auto mb = ms.removeFromLeft(18), sb = ms.withTrimmedLeft(2);
        g.setColour(info.mute ? theme::bad : theme::panel2);
        g.fillRoundedRectangle(mb.toFloat(), 2.f);
        g.setColour(info.solo ? theme::inst : theme::panel2);
        g.fillRoundedRectangle(sb.toFloat(), 2.f);
        g.setColour(info.mute ? juce::Colours::black : theme::dim);
        g.setFont(theme::ui(11.f, true));
        g.drawText("M", mb, juce::Justification::centred);
        g.setColour(info.solo ? juce::Colours::black : theme::dim);
        g.drawText("S", sb, juce::Justification::centred);
        g.setColour(theme::readable(info.colour, theme::panel));
        g.setFont(theme::ui(13.f, true));
        g.drawText(juce::String(t + 1).paddedLeft('0', 2) + " " + info.name, top.withTrimmedLeft(5).removeFromTop(19), juce::Justification::centredLeft, true);
        g.setColour(theme::dim);
        g.setFont(theme::ui(11.f));
        g.drawText(info.sound, top.withTrimmedLeft(5).withTrimmedTop(18), juce::Justification::centredLeft, true);

        // lane names (click = select the lane, right-click = its menu)
        const int ly = laneRowY(), lh = headerH() - 2 - laneRowY();
        g.setColour(theme::bg.withAlpha(0.6f));
        g.fillRect(x, ly, w - 2, lh);
        for (int f : fields) {
            if (f == Fv1 || f == Fv2) continue;  // the FX header spans its value lane too
            auto r = fieldRect(t, f, firstRow_).withY(ly).withHeight(lh);
            if (f == Fx1 || f == Fx2) r = r.withRight(fieldRect(t, f + 1, firstRow_).getRight());
            juce::String label = laneName(f);
            juce::Colour col = theme::dim;
            if (f == Fx1 || f == Fx2) {
                col = f == Fx1 ? theme::fx1 : theme::fx2;
                // the command on the cursor's row, by name: what this FX lane is doing there
                if (curStep)
                    if (const char* code = fxOf(*curStep, f); code[0]) {
                        const auto* c = fxinfo::find(code);
                        label = c ? juce::String(c->label) : juce::String(code).substring(0, 2) + "?";
                    }
            } else if (isAuto(f)) {
                const auto& l = info.lanes[size_t(f - Au0)];
                label = l.label;
                col = l.param >= 0 ? theme::autoLane : theme::dim;
            } else if (f == Ins) {
                col = theme::inst;
            } else if (f == Vol) {
                col = theme::vol;
            } else {
                col = theme::note;
            }
            const bool curLane = t == cur_.track && (cur_.field == f || ((f == Fx1 || f == Fx2) && cur_.field == f + 1));
            if (curLane) {
                g.setColour(col.withAlpha(0.18f));
                g.fillRect(r);
            }
            g.setColour(col);
            g.setFont(theme::ui(10.f, true));
            g.drawFittedText(label, r.reduced(0, 1), juce::Justification::centred, 1, 0.55f);
        }
        // "+" adds an automation lane (synth engines)
        if (!info.engine.empty() && laneCount(t) < mt::kAutoLanes) {
            const auto r = juce::Rectangle<int>(x + w - 2 - int(charW_ * 1.6f), ly, int(charW_ * 1.5f), lh);
            g.setColour(theme::autoLane.withAlpha(0.8f));
            g.setFont(theme::ui(12.f, true));
            g.drawText("+", r, juce::Justification::centred);
        }

        // column separator
        g.setColour(theme::line);
        g.fillRect(x + w - 2, headerH(), 1, getHeight() - headerH());
        if (laneCount(t) > 0) {  // a hairline before the automation lanes
            g.setColour(theme::line.withAlpha(0.6f));
            const int ax = fieldRect(t, Au0, firstRow_).getX() - int(charW_ * 0.5f) + 1;
            g.fillRect(ax, headerH(), 1, getHeight() - headerH());
        }

        // cells
        g.setFont(mono);
        for (int i = 0; i <= vr; ++i) {
            const int row = firstRow_ + i;
            if (row >= pat_.length) break;
            const mt::Step* sp = pat_.get(t, row);
            if (!sp) continue;
            const auto& s = *sp;
            for (int f : fields) {
                auto r = fieldRect(t, f, row);
                if (inSelection(t, f, row)) {
                    g.setColour(theme::accent.withAlpha(0.2f));
                    g.fillRect(r.expanded(int(charW_ * 0.5f), 0).withTrimmedLeft(int(charW_ * 0.5f) - 1));
                }
                juce::String txt;
                juce::Colour col = theme::dim.withAlpha(0.5f);
                switch (f) {
                    case Note:
                        if (s.note == mt::kNoteOff) { txt = "OFF"; col = theme::bad; }
                        else if (s.note >= 0) { txt = mt::noteName(s.note); col = s.chordN >= 2 ? theme::chord : theme::note; }
                        else if (s.hasDrums()) { txt = "DRM"; col = theme::drum; }
                        else txt = "...";
                        break;
                    case Ins: txt = num(s.inst, 2); if (s.inst >= 0) col = theme::inst; break;
                    case Vol: txt = num(s.vol, 3); if (s.vol >= 0) col = theme::vol; break;
                    case Fx1: case Fx2: {
                        const char* code = fxOf(s, f);
                        txt = code[0] ? juce::String(code).substring(0, 2) : juce::String("..");
                        if (code[0]) {
                            const auto* c = fxinfo::find(code);
                            col = f == Fx1 ? theme::fx1 : theme::fx2;
                            if (!c || !c->plays) col = col.withAlpha(0.45f);  // kept for the app, not played here
                        }
                        break;
                    }
                    case Fv1: txt = num(s.fv1, 3); if (s.fv1 >= 0) col = theme::fx1; break;
                    case Fv2: txt = num(s.fv2, 3); if (s.fv2 >= 0) col = theme::fx2; break;
                    default: {
                        const int v = s.au[size_t(f - Au0)];
                        txt = num(v, 3);
                        if (v >= 0) col = theme::autoLane;
                        break;
                    }
                }
                if (t == cur_.track && row == cur_.row && f == cur_.field) {
                    g.setColour(hasKeyboardFocus(true) ? theme::accent : theme::dim);
                    g.fillRect(r);
                    col = juce::Colours::black;
                    if (!typed_.empty() && f != Note) txt = juce::String(typed_).paddedRight(' ', fieldLen(f));
                }
                g.setColour(col);
                g.drawText(txt, r, juce::Justification::centred, false);
            }
        }
    }
    if (tracks_.size() > size_t(vt)) {
        g.setColour(theme::dim);
        g.setFont(theme::ui(11.f));
        g.drawText("TRACKS " + juce::String(firstTrack_ + 1) + "-" + juce::String(juce::jmin(int(tracks_.size()), firstTrack_ + vt)) + " OF " +
                       juce::String(tracks_.size()) + "  (TAB / SHIFT+TAB)",
                   getLocalBounds().removeFromBottom(14).withTrimmedRight(6), juce::Justification::centredRight);
    }
}

juce::String PatternGrid::getTooltip() {
    const auto p = getMouseXYRelative();
    const int t = trackAt(p.x);
    if (t < 0) return {};
    const auto& info = tracks_[size_t(t)];
    if (p.y < laneRowY())
        return "Click: select the whole track (then copy / cut / paste). Right-click: track menu (copy, paste, sound + settings, automation lanes)";
    const int f = fieldAt(t, p.x);
    if (p.y < headerH()) {
        const int x = int(trackX(t)), w = int(charW_ * float(trackChars(t)));
        if (!info.engine.empty() && laneCount(t) < mt::kAutoLanes && p.x >= x + w - 2 - int(charW_ * 1.6f))
            return "Add an automation lane: pick a parameter of this track's sound";
        if (isAuto(f)) return info.lanes[size_t(f - Au0)].tip;
        if (f == Fx1 || f == Fv1 || f == Fx2 || f == Fv2) {
            juce::String s = laneName(f) + " lane: the name shows the command on the cursor's row. Right-click a cell to pick a command.";
            if (const auto* st = pat_.get(t, cur_.row); st && fxOf(*st, f)[0]) s = laneName(f) + " (row " + juce::String(cur_.row) + "): " + fxinfo::describe(fxOf(*st, f), fxValOf(*st, f));
            return s;
        }
        return laneName(f) + " lane. Click: select it for the whole pattern. Right-click: lane menu";
    }
    Cursor c;
    if (!hitTest(p, c)) return {};
    const auto* st = pat_.get(c.track, c.row);
    if (!st) return {};
    if ((c.field == Fx1 || c.field == Fv1 || c.field == Fx2 || c.field == Fv2) && fxOf(*st, c.field)[0])
        return fxinfo::describe(fxOf(*st, c.field), fxValOf(*st, c.field));
    if (isAuto(c.field)) {
        const auto& l = info.lanes[size_t(c.field - Au0)];
        const int v = st->au[size_t(c.field - Au0)];
        if (v >= 0 && l.param >= 0)
            if (const auto* spec = syn::engine(info.engine)) {
                const auto& pp = spec->params[size_t(l.param)];
                return l.label + " = " + util::utf8(syn::display(pp, syn::fromNorm(pp, v / 127.0)));
            }
    }
    return {};
}

void PatternGrid::describeCursor() {
    const auto* st = pat_.get(cur_.track, cur_.row);
    if (!st || cur_.track >= int(tracks_.size())) return;
    const int f = cur_.field;
    if ((f == Fx1 || f == Fv1 || f == Fx2 || f == Fv2) && fxOf(*st, f)[0]) {
        status(laneName(f) + ": " + fxinfo::describe(fxOf(*st, f), fxValOf(*st, f)));
    } else if (isAuto(f)) {
        const auto& l = tracks_[size_t(cur_.track)].lanes[size_t(f - Au0)];
        juce::String s = "A" + juce::String(f - Au0 + 1) + ": " + l.label;
        const int v = st->au[size_t(f - Au0)];
        if (v >= 0 && l.param >= 0)
            if (const auto* spec = syn::engine(tracks_[size_t(cur_.track)].engine)) {
                const auto& pp = spec->params[size_t(l.param)];
                s << " = " << util::utf8(syn::display(pp, syn::fromNorm(pp, v / 127.0))) << "  (" << v << ")";
            }
        status(s);
    }
}

// ---- cursor and selection --------------------------------------------------------------------------------------------
PatternGrid::Sel PatternGrid::selection() const {
    int ta = anchor_.track, ia = juce::jmax(0, fieldIndex(anchor_.track, anchor_.field));
    int tc = cur_.track, ic = juce::jmax(0, fieldIndex(cur_.track, cur_.field));
    if (tc < ta || (tc == ta && ic < ia)) { std::swap(ta, tc); std::swap(ia, ic); }
    return {ta, ia, tc, ic, juce::jmin(anchor_.row, cur_.row), juce::jmax(anchor_.row, cur_.row)};
}

bool PatternGrid::inSelection(int t, int f, int row) const {
    if (!hasSel_) return false;
    const auto s = selection();
    if (row < s.r0 || row > s.r1 || t < s.t0 || t > s.t1) return false;
    const int fi = fieldIndex(t, f);
    if (fi < 0) return false;
    if (t == s.t0 && fi < s.i0) return false;
    if (t == s.t1 && fi > s.i1) return false;
    return true;
}

void PatternGrid::forEachSelected(const std::function<void(int, int, int)>& fn) const {
    if (!hasSel_) {
        fn(cur_.track, cur_.field, cur_.row);
        return;
    }
    const auto s = selection();
    for (int t = s.t0; t <= s.t1; ++t) {
        const auto fs = fieldsOf(t);
        for (int i = 0; i < int(fs.size()); ++i) {
            if ((t == s.t0 && i < s.i0) || (t == s.t1 && i > s.i1)) continue;
            for (int r = s.r0; r <= s.r1; ++r) fn(t, fs[size_t(i)], r);
        }
    }
}

void PatternGrid::selectTrack(int t, bool extend) {
    clearTyped();
    const int last = juce::jmax(0, pat_.length - 1);
    const int from = extend && hasSel_ ? anchor_.track : (extend ? cur_.track : t);
    const int lo = juce::jmin(from, t), hi = juce::jmax(from, t);
    anchor_ = {lo, Note, 0};
    const int oldTrack = cur_.track;
    cur_ = {hi, fieldsOf(hi).back(), last};
    if (t < hi) cur_.track = hi;  // the cursor sits at the far corner
    hasSel_ = true;
    ensureVisible();
    repaint();
    if (cur_.track != oldTrack && onTrackChanged) onTrackChanged();
    status(lo == hi ? "Track " + juce::String(t + 1) + " selected: Cmd+C copy, Cmd+X cut, Cmd+V paste, Del clear"
                    : "Tracks " + juce::String(lo + 1) + "-" + juce::String(hi + 1) + " selected");
}

void PatternGrid::selectLane(int t, int f, bool extend) {
    clearTyped();
    const int last = juce::jmax(0, pat_.length - 1);
    const int oldTrack = cur_.track;
    if (!(extend && hasSel_)) anchor_ = {t, f, 0};
    anchor_.row = 0;
    cur_ = {t, f, last};
    hasSel_ = true;
    ensureVisible();
    repaint();
    if (cur_.track != oldTrack && onTrackChanged) onTrackChanged();
    status(laneName(f) + (isAuto(f) && f - Au0 < laneCount(t) ? " " + tracks_[size_t(t)].lanes[size_t(f - Au0)].label : juce::String()) +
           " lane of track " + juce::String(t + 1) + " selected: Cmd+C copy, Cmd+V paste (into any lane of the same kind), Cmd+I interpolate");
}

void PatternGrid::ensureVisible() {
    const int vr = visibleRows();
    if (cur_.row < firstRow_) firstRow_ = cur_.row;
    if (cur_.row >= firstRow_ + vr) firstRow_ = cur_.row - vr + 1;
    firstRow_ = juce::jlimit(0, juce::jmax(0, pat_.length - vr), firstRow_);
    if (cur_.track < firstTrack_) firstTrack_ = cur_.track;
    while (firstTrack_ < cur_.track && cur_.track >= firstTrack_ + visibleTracks()) ++firstTrack_;
    // no empty space at the right when there are tracks to the left to show
    while (firstTrack_ > 0) {
        float w = 0;
        for (int t = firstTrack_ - 1; t < int(tracks_.size()); ++t) w += charW_ * float(trackChars(t));
        if (w > float(getWidth() - rowNumW())) break;
        --firstTrack_;
    }
    firstTrack_ = juce::jlimit(0, juce::jmax(0, int(tracks_.size()) - 1), firstTrack_);
}

void PatternGrid::moveCursor(int dRow, int dField, bool extend) {
    clearTyped();
    if (extend && !hasSel_) { anchor_ = cur_; hasSel_ = true; }
    if (!extend) hasSel_ = false;
    const int oldTrack = cur_.track;
    if (dRow != 0) {
        const int len = juce::jmax(1, pat_.length);
        cur_.row = ((cur_.row + dRow) % len + len) % len;  // wraps, as the app's cursor does
    }
    if (dField != 0) {
        auto fs = fieldsOf(cur_.track);
        int i = fieldIndex(cur_.track, cur_.field) + dField;
        if (i < 0) {
            if (cur_.track > 0) { --cur_.track; cur_.field = fieldsOf(cur_.track).back(); }
            else cur_.field = fs.front();
        } else if (i >= int(fs.size())) {
            if (cur_.track + 1 < int(tracks_.size())) { ++cur_.track; cur_.field = Note; }
            else cur_.field = fs.back();
        } else {
            cur_.field = fs[size_t(i)];
        }
    }
    ensureVisible();
    repaint();
    describeCursor();
    if (cur_.track != oldTrack && onTrackChanged) onTrackChanged();
}

void PatternGrid::moveTrack(int d) {
    clearTyped();
    hasSel_ = false;
    const int n = int(tracks_.size());
    if (n == 0) return;
    cur_.track = ((cur_.track + d) % n + n) % n;
    if (!hasField(cur_.track, cur_.field)) cur_.field = fieldsOf(cur_.track).back();
    ensureVisible();
    repaint();
    if (onTrackChanged) onTrackChanged();
}

// ---- editing ---------------------------------------------------------------------------------------------------------
void PatternGrid::pushUndo() {
    undo_.emplace_back(patIndex_, pat_);
    if (undo_.size() > 200) undo_.erase(undo_.begin());
    redo_.clear();
}

void PatternGrid::editSteps(const std::function<void(mt::Pattern&)>& fn, bool sounds, bool undo) {
    if (undo) pushUndo();
    const int pi = patIndex_;
    proc_.edit([&](mt::Song& s) {
        if (pi >= 0 && pi < int(s.patterns.size())) fn(s.patterns[size_t(pi)]);
    }, sounds);
    refresh();
}

void PatternGrid::undo() {
    if (undo_.empty()) return;
    auto [pi, p] = undo_.back();
    undo_.pop_back();
    redo_.emplace_back(patIndex_, pat_);
    proc_.edit([&](mt::Song& s) { if (pi < int(s.patterns.size())) s.patterns[size_t(pi)] = p; }, true);
    refresh();
    status("Undo");
}

void PatternGrid::redo() {
    if (redo_.empty()) return;
    auto [pi, p] = redo_.back();
    redo_.pop_back();
    undo_.emplace_back(patIndex_, pat_);
    proc_.edit([&](mt::Song& s) { if (pi < int(s.patterns.size())) s.patterns[size_t(pi)] = p; }, true);
    refresh();
    status("Redo");
}

void PatternGrid::enterNote(int midi) {
    if (cur_.track >= int(tracks_.size())) return;
    const int t = cur_.track, row = cur_.row;
    const int di = tracks_[size_t(t)].defaultInst;
    int slot = -1, vol = -1;
    editSteps([&](mt::Pattern& p) {
        auto& s = p.at(t, row);
        s.note = int16_t(midi);
        if (midi >= 0) {
            s.chordN = 0;
            s.chordSym.clear();
            if (s.inst < 0 && di >= 1) s.inst = int16_t(di);
            slot = s.inst >= 1 ? s.inst - 1 : -1;
            vol = s.vol;
        }
    }, midi >= 0 && di >= 1);
    if (midi >= 0 && !proc_.internalPlaying() && !proc_.hostPlaying()) proc_.previewNote(t, midi, slot, vol);
    moveCursor(stepJump, 0, false);
}

void PatternGrid::recordNote(int midi, int velocity) {
    if (cur_.track >= int(tracks_.size())) return;
    // while the sequencer plays, the note lands on the row that is playing (step record otherwise)
    const int t = cur_.track;
    const int row = playRow_ >= 0 ? playRow_ : cur_.row;
    const int di = tracks_[size_t(t)].defaultInst;
    editSteps([&](mt::Pattern& p) {
        if (row >= p.length) return;
        auto& s = p.at(t, row);
        s.note = int16_t(midi);
        s.vol = int16_t(juce::jlimit(1, 127, velocity));
        s.chordN = 0;
        s.chordSym.clear();
        if (s.inst < 0 && di >= 1) s.inst = int16_t(di);
    }, di >= 1);
    if (playRow_ < 0) moveCursor(stepJump, 0, false);
}

void PatternGrid::recordAutomation(int track, int lane, int value) {
    refresh();  // the lane may have just been added
    if (track < 0 || track >= int(tracks_.size()) || lane < 0 || lane >= laneCount(track)) return;
    const int row = playRow_ >= 0 ? playRow_ : cur_.row;
    // one undo step per gesture, not per tick of the knob
    const auto now = juce::Time::getMillisecondCounter();
    const bool undo = now - lastRecUndo_ > 1500;
    lastRecUndo_ = now;
    editSteps([&](mt::Pattern& p) {
        if (track < int(p.tracks.size()) && row < p.length) p.at(track, row).au[size_t(lane)] = int16_t(juce::jlimit(0, 127, value));
    }, false, undo);
}

void PatternGrid::enterDigitOrLetter(juce::juce_wchar c) {
    const int f = cur_.field, t = cur_.track, row = cur_.row;
    if (f == Fx1 || f == Fx2) {
        if (!juce::CharacterFunctions::isLetterOrDigit(c)) return;
        typed_ += char(juce::CharacterFunctions::toUpperCase(c));
        if (typed_.size() < 2) { repaint(); return; }
        const std::string code = typed_.substr(0, 2);
        clearTyped();
        setFxCommand(t, f, row, code.c_str());
        cur_.field = f + 1;  // on to the value
        repaint();
        describeCursor();
        return;
    }
    if (!juce::CharacterFunctions::isDigit(c)) return;
    typed_ += char(c);
    const int value = juce::jmin(fieldMax(f), std::stoi(typed_));
    const bool full = int(typed_.size()) >= fieldLen(f);
    editSteps([&](mt::Pattern& p) { setNum(p.at(t, row), f, f == Ins ? (value >= 1 ? value : -1) : value); }, f == Ins);
    if (full) {
        clearTyped();
        moveCursor(stepJump, 0, false);
    } else {
        repaint();
    }
}

void PatternGrid::setFxCommand(int t, int f, int row, const char* code) {
    const int cf = f == Fx1 || f == Fv1 ? Fx1 : Fx2;
    editSteps([&](mt::Pattern& p) {
        if (t >= int(p.tracks.size()) || row >= p.length) return;
        auto& s = p.at(t, row);
        char* dst = cf == Fx1 ? s.fx1 : s.fx2;
        auto& v = cf == Fx1 ? s.fv1 : s.fv2;
        if (!code || !code[0]) { dst[0] = dst[1] = 0; v = -1; return; }
        dst[0] = code[0]; dst[1] = code[1]; dst[2] = 0;
        if (v < 0) v = 0;
    });
}

void PatternGrid::clearField(bool wholeStep) {
    if (!hasSel_) {
        const int t = cur_.track, r = cur_.row, f = cur_.field;
        editSteps([&](mt::Pattern& p) {
            if (t >= int(p.tracks.size()) || r >= p.length) return;
            auto& s = p.at(t, r);
            if (wholeStep) { s = mt::Step{}; return; }
            clearOne(s, f);
            if (f == Fx1 || f == Fv1) { clearOne(s, Fx1); clearOne(s, Fv1); }
            if (f == Fx2 || f == Fv2) { clearOne(s, Fx2); clearOne(s, Fv2); }
        }, true);
        moveCursor(stepJump, 0, false);
        return;
    }
    editSteps([&](mt::Pattern& p) {
        forEachSelected([&](int t, int f, int r) {
            if (t >= int(p.tracks.size()) || r >= p.length) return;
            if (wholeStep) p.at(t, r) = mt::Step{};
            else clearOne(p.at(t, r), f);
        });
    }, true);
    status("Cleared");
}

void PatternGrid::copySel(bool cut) {
    clip_.clear();
    if (!hasSel_) {  // no selection: the cursor's whole step
        ClipTrack c;
        c.fields = fieldsOf(cur_.track);
        if (const auto* s = pat_.get(cur_.track, cur_.row)) c.steps.push_back(*s);
        clip_.push_back(c);
    } else {
        const auto s = selection();
        for (int t = s.t0; t <= s.t1; ++t) {
            ClipTrack c;
            const auto fs = fieldsOf(t);
            for (int i = 0; i < int(fs.size()); ++i)
                if (!((t == s.t0 && i < s.i0) || (t == s.t1 && i > s.i1))) c.fields.push_back(fs[size_t(i)]);
            for (int r = s.r0; r <= s.r1; ++r)
                if (const auto* st = pat_.get(t, r)) c.steps.push_back(*st);
            clip_.push_back(c);
        }
    }
    const int rows = clip_.empty() ? 0 : int(clip_[0].steps.size());
    juce::String what;
    if (clip_.size() == 1 && clip_[0].fields.size() == 1) what = laneName(clip_[0].fields[0]) + " lane";
    else if (clip_.size() == 1) what = "track " + juce::String((hasSel_ ? selection().t0 : cur_.track) + 1);
    else what = juce::String(clip_.size()) + " tracks";
    status(juce::String(cut ? "Cut " : "Copied ") + juce::String(rows) + " steps of " + what);
    if (cut && hasSel_) {
        editSteps([&](mt::Pattern& p) {
            forEachSelected([&](int t, int f, int r) {
                if (t < int(p.tracks.size()) && r < p.length) clearOne(p.at(t, r), f);
            });
        }, true);
    } else if (cut) {
        const int t = cur_.track, r = cur_.row;
        editSteps([&](mt::Pattern& p) { if (t < int(p.tracks.size()) && r < p.length) p.at(t, r) = mt::Step{}; }, true);
    }
}

void PatternGrid::paste() {
    if (clip_.empty()) { status("Nothing copied yet"); return; }
    const int t0 = hasSel_ ? selection().t0 : cur_.track;
    const int r0 = hasSel_ ? selection().r0 : cur_.row;
    // one lane copied: it goes into the cursor's lane when that holds the same kind of value (A1 → A3, FX1 → FX2, VOL → A2)
    const bool oneLane = clip_.size() == 1 && clip_[0].fields.size() == 1;
    const int curField = hasSel_ ? fieldsOf(t0)[size_t(selection().i0)] : cur_.field;
    const int dstLane = oneLane && fieldKind(curField) == fieldKind(clip_[0].fields[0]) ? curField : -1;
    int missing = 0;
    editSteps([&](mt::Pattern& p) {
        for (size_t i = 0; i < clip_.size(); ++i) {
            const int tt = t0 + int(i);
            if (tt >= int(p.tracks.size())) break;
            for (int fs : clip_[i].fields) {
                const int fd = dstLane >= 0 ? dstLane : fs;
                if (!hasField(tt, fd) && !(fd == Fx2 || fd == Fv2)) { ++missing; continue; }
                for (size_t r = 0; r < clip_[i].steps.size(); ++r) {
                    const int rr = r0 + int(r);
                    if (rr >= p.length) break;
                    copyOne(p.at(tt, rr), clip_[i].steps[r], fd, fs);
                }
            }
        }
    }, true);
    status(missing ? "Pasted (lanes this track doesn't have were left out)" : "Pasted");
}

void PatternGrid::interpolate() {
    if (!hasSel_) { status("Select rows in a lane first (click a lane name, or Shift+arrows), then Cmd+I"); return; }
    const auto s = selection();
    if (s.r1 - s.r0 < 2) { status("Select at least 3 rows to interpolate"); return; }
    editSteps([&](mt::Pattern& p) {
        for (int t = s.t0; t <= s.t1 && t < int(p.tracks.size()); ++t) {
            const auto fs = fieldsOf(t);
            for (int i = 0; i < int(fs.size()); ++i) {
                if ((t == s.t0 && i < s.i0) || (t == s.t1 && i > s.i1)) continue;
                const int f = fs[size_t(i)];
                if (fieldKind(f) != 3) continue;
                int ra = -1, rb = -1;
                for (int r = s.r0; r <= s.r1 && r < p.length; ++r)
                    if (getNum(p.at(t, r), f) >= 0) { if (ra < 0) ra = r; rb = r; }
                if (ra < 0 || rb <= ra) continue;
                const int va = getNum(p.at(t, ra), f), vb = getNum(p.at(t, rb), f);
                for (int r = ra; r <= rb; ++r)
                    setNum(p.at(t, r), f, juce::roundToInt(va + double(vb - va) * double(r - ra) / double(rb - ra)));
            }
        }
    });
    status("Interpolated");
}

void PatternGrid::transpose(int semis) {
    std::vector<std::pair<int, int>> cells;
    if (!hasSel_) cells.emplace_back(cur_.track, cur_.row);
    else forEachSelected([&](int t, int f, int r) { if (f == Note) cells.emplace_back(t, r); });
    if (hasSel_ && cells.empty()) { status("Transpose works on the NOTE lane: include it in the selection"); return; }
    editSteps([&](mt::Pattern& p) {
        for (auto [t, r] : cells)
            if (t < int(p.tracks.size()) && r < p.length) {
                auto& s = p.at(t, r);
                if (s.note >= 0) s.note = int16_t(juce::jlimit(0, 127, s.note + semis));
            }
    });
    status("Transposed " + juce::String(semis > 0 ? "+" : "") + juce::String(semis));
}

void PatternGrid::insertGap(bool pull) {
    const int t = cur_.track, row = cur_.row;
    editSteps([&](mt::Pattern& p) {
        if (t >= int(p.tracks.size())) return;
        auto& col = p.tracks[size_t(t)];
        if (pull) {  // delete the step, pull the rest up
            col.erase(col.begin() + row);
            col.push_back(mt::Step{});
        } else {     // insert an empty step, push the rest down
            col.insert(col.begin() + row, mt::Step{});
            col.pop_back();
        }
    }, true);
}

// ---- automation lanes and track settings -------------------------------------------------------------------------------
namespace {
double patchNorm(const mt::Sound& snd, const std::string& id) {
    const auto* spec = syn::engine(snd.engine);
    if (!spec) return 0.5;
    const int i = spec->index(id);
    if (i < 0) return 0.5;
    const auto patch = mt::patchOf(*spec, snd);
    return syn::toNorm(spec->params[size_t(i)], patch[size_t(i)]);
}
}  // namespace

void PatternGrid::addLane(int t, const std::string& paramId) {
    const int lane = proc_.addAutoLane(t, paramId);
    if (lane < 0) { status("A track has at most 8 automation lanes"); return; }
    refresh();
    status("Lane A" + juce::String(lane + 1) + " drives " + tracks_[size_t(t)].lanes[size_t(lane)].label + " (Reaper: T" +
           juce::String(t + 1).paddedLeft('0', 2) + " A" + juce::String(lane + 1) + ")");
}

void PatternGrid::setLaneParam(int t, int lane, const std::string& paramId) {
    bool taken = false;
    double norm = 0.5;
    proc_.edit([&](mt::Song& s) {
        if (t >= s.trackCount()) return;
        auto& ap = s.tracks[size_t(t)].autoParams;
        if (lane >= int(ap.size())) return;
        for (size_t k = 0; k < ap.size(); ++k)
            if (int(k) != lane && ap[k] == paramId) taken = true;
        if (taken) return;
        ap[size_t(lane)] = paramId;
        norm = patchNorm(s.trackSound(t), paramId);
    });
    if (taken) { status("Another lane already drives that parameter"); return; }
    proc_.syncAutoParam(t, lane, norm);
    refresh();
}

void PatternGrid::removeLane(int t, int lane) {
    proc_.edit([&](mt::Song& s) { s.removeAutoLane(t, lane); });
    undo_.clear();  // the lanes moved: older snapshots don't line up any more
    redo_.clear();
    hasSel_ = false;
    refresh();
    status("Lane A" + juce::String(lane + 1) + " removed");
}

void PatternGrid::copyTrackSettings(int t) {
    proc_.read([&](const mt::Song& s) { if (t < s.trackCount()) trackClip_ = s.tracks[size_t(t)]; });
    status("Copied track " + juce::String(t + 1) + "'s sound and settings");
}

void PatternGrid::pasteTrackSettings(int t) {
    if (!trackClip_) return;
    const mt::Track src = *trackClip_;
    proc_.edit([&](mt::Song& s) {
        if (t >= s.trackCount()) return;
        auto& d = s.tracks[size_t(t)];
        // the sound, what it plays and how; the name, colour, MIDI channel, mute and solo stay
        d.own = src.own;
        d.defaultInst = src.defaultInst;
        d.volume = src.volume;
        d.pan = src.pan;
        d.hold = src.hold;
        d.ownOutput = src.ownOutput;
        d.autoParams = src.autoParams;
        d.ext = src.ext;
    }, true);
    if (onTrackChanged) onTrackChanged();
    refresh();
    status("Pasted sound and settings onto track " + juce::String(t + 1));
}

void PatternGrid::addParamItems(juce::PopupMenu& m, int t, const std::function<void(const std::string&)>& pick, const std::string& current) {
    if (t < 0 || t >= int(tracks_.size())) return;
    std::vector<std::string> bound;
    for (const auto& l : tracks_[size_t(t)].lanes) bound.push_back(l.id);
    if (tracks_[size_t(t)].ext) {
        const auto& names = tracks_[size_t(t)].extNames;
        if (names.empty()) { m.addItem("(add the instrument's parameters in the side panel)", false, false, nullptr); return; }
        for (int i = 0; i < int(names.size()); ++i) {
            const std::string id = mt::extParamId(i);
            const bool isBound = std::find(bound.begin(), bound.end(), id) != bound.end();
            const bool isCurrent = id == current;
            m.addItem(names[size_t(i)].empty() ? "EXT " + juce::String(i + 1) : util::utf8(names[size_t(i)]).toUpperCase(), !isBound || isCurrent,
                      isBound || isCurrent, [pick, id] { pick(id); });
        }
        return;
    }
    const auto* spec = syn::engine(tracks_[size_t(t)].engine);
    if (!spec) { m.addItem("(this track's sound has no parameters)", false, false, nullptr); return; }
    std::vector<bool> placed(spec->params.size(), false);
    auto item = [&](juce::PopupMenu& sub, int i) {
        const auto& p = spec->params[size_t(i)];
        if (p.kind != 'k') return;  // knobs only: a ramp across a switch means nothing
        const bool isBound = std::find(bound.begin(), bound.end(), p.id) != bound.end();
        const bool isCurrent = p.id == current;
        juce::Component::SafePointer<PatternGrid> sp(this);
        const std::string id = p.id;
        sub.addItem(util::utf8(p.label).toUpperCase(), !isBound || isCurrent, isBound || isCurrent, [sp, pick, id] { if (sp) pick(id); });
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
}

void PatternGrid::showHeaderMenu(int t, int f) {
    if (t < 0 || t >= int(tracks_.size())) return;
    juce::Component::SafePointer<PatternGrid> sp(this);
    auto act = [sp](std::function<void(PatternGrid&)> fn) { return [sp, fn] { if (sp) fn(*sp); }; };
    juce::PopupMenu m;
    if (f < 0) {
        m.addSectionHeader("TRACK " + juce::String(t + 1) + "  " + tracks_[size_t(t)].name);
        m.addItem("Copy track (this pattern)", act([t](PatternGrid& g) { g.selectTrack(t, false); g.copySel(false); }));
        m.addItem("Cut track", act([t](PatternGrid& g) { g.selectTrack(t, false); g.copySel(true); }));
        m.addItem("Paste here", !clip_.empty(), false, act([t](PatternGrid& g) { g.hasSel_ = false; g.cur_ = {t, Note, 0}; g.paste(); }));
        m.addItem("Clear track", act([t](PatternGrid& g) { g.selectTrack(t, false); g.clearField(false); }));
        m.addSeparator();
        m.addItem("Copy sound + settings", act([t](PatternGrid& g) { g.copyTrackSettings(t); }));
        m.addItem("Paste sound + settings", trackClip_.has_value(), false, act([t](PatternGrid& g) { g.pasteTrackSettings(t); }));
        m.addSeparator();
        juce::PopupMenu add;
        addParamItems(add, t, [sp, t](const std::string& id) { if (sp) sp->addLane(t, id); });
        m.addSubMenu("Add automation lane", add, laneCount(t) < mt::kAutoLanes && !tracks_[size_t(t)].engine.empty());
        if (laneCount(t) > 0) {
            juce::PopupMenu rem;
            for (int k = 0; k < laneCount(t); ++k)
                rem.addItem("A" + juce::String(k + 1) + "  " + tracks_[size_t(t)].lanes[size_t(k)].label, act([t, k](PatternGrid& g) { g.removeLane(t, k); }));
            m.addSubMenu("Remove automation lane", rem);
        }
    } else {
        const int lf = f == Fv1 ? Fx1 : f == Fv2 ? Fx2 : f;
        juce::String name = laneName(lf);
        if (isAuto(lf)) name << "  " << tracks_[size_t(t)].lanes[size_t(lf - Au0)].label;
        m.addSectionHeader(name + " LANE, TRACK " + juce::String(t + 1));
        const auto sel = [lf, t](PatternGrid& g) {
            g.selectLane(t, lf, false);
            if (lf == Fx1 || lf == Fx2) g.cur_.field = lf + 1;  // the command and its value go together
        };
        m.addItem("Copy lane", act([sel](PatternGrid& g) { sel(g); g.copySel(false); }));
        m.addItem("Cut lane", act([sel](PatternGrid& g) { sel(g); g.copySel(true); }));
        m.addItem("Paste into this lane", !clip_.empty(), false, act([t, lf](PatternGrid& g) { g.hasSel_ = false; g.cur_ = {t, lf, 0}; g.paste(); }));
        m.addItem("Clear lane", act([sel](PatternGrid& g) { sel(g); g.clearField(false); }));
        if (fieldKind(lf) == 3 || lf == Fx1 || lf == Fx2)
            m.addItem("Interpolate lane (first to last value)", act([t, lf](PatternGrid& g) {
                g.selectLane(t, lf == Fx1 ? Fv1 : lf == Fx2 ? Fv2 : lf, false);
                g.interpolate();
            }));
        if (isAuto(lf)) {
            const int k = lf - Au0;
            m.addSeparator();
            juce::PopupMenu change;
            addParamItems(change, t, [sp, t, k](const std::string& id) { if (sp) sp->setLaneParam(t, k, id); }, tracks_[size_t(t)].lanes[size_t(k)].id);
            m.addSubMenu("Drive another parameter", change);
            m.addItem("Remove lane A" + juce::String(k + 1), act([t, k](PatternGrid& g) { g.removeLane(t, k); }));
        }
        if (lf == Fx1 || lf == Fx2) {
            m.addSeparator();
            m.addSectionHeader("COMMANDS (right-click a cell to set one)");
            for (const auto& c : fxinfo::commands())
                if (c.plays) m.addItem(juce::String(c.code) + "  " + c.label + "  -  " + c.hint, false, false, nullptr);
        }
    }
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition());
}

void PatternGrid::showCellMenu(int t, int f, int row) {
    juce::Component::SafePointer<PatternGrid> sp(this);
    auto act = [sp](std::function<void(PatternGrid&)> fn) { return [sp, fn] { if (sp) fn(*sp); }; };
    juce::PopupMenu m;
    if (f == Fx1 || f == Fv1 || f == Fx2 || f == Fv2) {
        const auto* st = pat_.get(t, row);
        const char* cur = st ? fxOf(*st, f) : "";
        m.addSectionHeader(laneName(f) + " COMMAND, ROW " + juce::String(row));
        juce::PopupMenu appOnly;
        for (const auto& c : fxinfo::commands()) {
            const std::string code = c.code;
            const bool ticked = cur[0] == c.code[0] && cur[1] == c.code[1];
            auto fn = act([t, f, row, code](PatternGrid& g) { g.setFxCommand(t, f, row, code.c_str()); g.describeCursor(); });
            const auto text = juce::String(c.code) + "  " + c.label + "  -  " + c.hint;
            if (c.plays) m.addItem(text, true, ticked, fn);
            else appOnly.addItem(text, true, ticked, fn);
        }
        m.addSubMenu("Web app only (not played here)", appOnly);
        m.addItem("No command", cur[0] != 0, false, act([t, f, row](PatternGrid& g) { g.setFxCommand(t, f, row, ""); }));
        m.addSeparator();
    }
    m.addItem("Copy", act([](PatternGrid& g) { g.copySel(false); }));
    m.addItem("Cut", act([](PatternGrid& g) { g.copySel(true); }));
    m.addItem("Paste", !clip_.empty(), false, act([](PatternGrid& g) { g.paste(); }));
    m.addItem("Clear", act([](PatternGrid& g) { g.clearField(false); }));
    m.addItem("Interpolate selection", hasSel_, false, act([](PatternGrid& g) { g.interpolate(); }));
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition());
}

// ---- input -----------------------------------------------------------------------------------------------------------
bool PatternGrid::keyPressed(const juce::KeyPress& k) {
    const auto mods = k.getModifiers();
    const bool cmd = mods.isCommandDown(), shift = mods.isShiftDown();
    const int code = k.getKeyCode();
    const juce::juce_wchar ch = k.getTextCharacter();

    if (cmd) {
        const auto lower = juce::CharacterFunctions::toLowerCase(juce::juce_wchar(code));
        if (lower == 'z') { shift ? redo() : undo(); return true; }
        if (lower == 'y') { redo(); return true; }
        if (lower == 'c') { copySel(false); return true; }
        if (lower == 'x') { copySel(true); return true; }
        if (lower == 'v') { paste(); return true; }
        if (lower == 'i') { interpolate(); return true; }
        if (lower == 'l') { selectLane(cur_.track, cur_.field, false); return true; }
        if (lower == 'a') {
            // the whole track; again: every track
            const auto s = selection();
            const bool wholeTrack = hasSel_ && s.t0 == s.t1 && s.i0 == 0 && s.i1 == int(fieldsOf(s.t0).size()) - 1 && s.r0 == 0 &&
                                    s.r1 == pat_.length - 1;
            if (wholeTrack && !tracks_.empty()) {
                anchor_ = {0, Note, 0};
                cur_ = {int(tracks_.size()) - 1, fieldsOf(int(tracks_.size()) - 1).back(), juce::jmax(0, pat_.length - 1)};
                hasSel_ = true;
                ensureVisible();
                repaint();
                if (onTrackChanged) onTrackChanged();
                status("All tracks selected");
            } else {
                selectTrack(cur_.track, false);
            }
            return true;
        }
        if (code == juce::KeyPress::upKey) { transpose(shift ? 12 : 1); return true; }
        if (code == juce::KeyPress::downKey) { transpose(shift ? -12 : -1); return true; }
        return false;
    }
    if (code == juce::KeyPress::upKey) { moveCursor(-1, 0, shift); return true; }
    if (code == juce::KeyPress::downKey) { moveCursor(1, 0, shift); return true; }
    if (code == juce::KeyPress::leftKey) { moveCursor(0, -1, shift); return true; }
    if (code == juce::KeyPress::rightKey) { moveCursor(0, 1, shift); return true; }
    if (code == juce::KeyPress::pageUpKey) { moveCursor(-juce::jmin(16, cur_.row == 0 ? 16 : cur_.row), 0, shift); return true; }
    if (code == juce::KeyPress::pageDownKey) { moveCursor(juce::jmin(16, juce::jmax(1, pat_.length - 1 - cur_.row)), 0, shift); return true; }
    if (code == juce::KeyPress::homeKey) { moveCursor(-cur_.row, 0, shift); return true; }
    if (code == juce::KeyPress::endKey) { moveCursor(pat_.length - 1 - cur_.row, 0, shift); return true; }
    if (code == juce::KeyPress::tabKey) { moveTrack(shift ? -1 : 1); return true; }
    if (code == juce::KeyPress::escapeKey) { hasSel_ = false; clearTyped(); repaint(); return true; }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { clearField(shift); return true; }
    if (code == juce::KeyPress::insertKey) { insertGap(shift); return true; }
    if (code == juce::KeyPress::spaceKey) {
        if (proc_.internalPlaying()) proc_.setInternalPlaying(false);
        else proc_.setInternalPlaying(true, 0);
        return true;
    }
    if (ch == '[') { octave = juce::jmax(0, octave - 1); status("Octave " + juce::String(octave)); return true; }
    if (ch == ']') { octave = juce::jmin(8, octave + 1); status("Octave " + juce::String(octave)); return true; }

    if (cur_.field == Note) {
        if (ch == '1' || ch == '`' || ch == '=') { enterNote(mt::kNoteOff); return true; }
        const int semi = semitoneForKey(ch);
        if (semi >= 0) {
            enterNote(juce::jlimit(0, 127, (octave + 1) * 12 + semi));
            return true;
        }
        return false;
    }
    if (ch != 0 && juce::CharacterFunctions::isLetterOrDigit(ch)) {
        enterDigitOrLetter(ch);
        return true;
    }
    return false;
}

void PatternGrid::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    clearTyped();
    const bool right = e.mods.isPopupMenu();
    // header
    if (e.y < headerH() && e.x >= rowNumW()) {
        const int t = trackAt(e.x);
        if (t < 0 || t >= int(tracks_.size())) return;
        const int x = int(trackX(t)), w = int(charW_ * float(trackChars(t)));
        if (e.y < laneRowY()) {
            // M / S buttons
            const int xr = x + w - 2;
            if (!right && e.x >= xr - 40 && e.y > 8 && e.y < laneRowY() - 4) {
                const bool mute = e.x < xr - 20;
                proc_.edit([&](mt::Song& s) {
                    if (t >= s.trackCount()) return;
                    if (mute) s.tracks[size_t(t)].mute = !s.tracks[size_t(t)].mute;
                    else s.tracks[size_t(t)].solo = !s.tracks[size_t(t)].solo;
                });
                refresh();
                return;
            }
            if (right) {
                if (t != cur_.track) { cur_.track = t; if (!hasField(t, cur_.field)) cur_.field = Note; if (onTrackChanged) onTrackChanged(); repaint(); }
                showHeaderMenu(t, -1);
            } else {
                selectTrack(t, e.mods.isShiftDown());
            }
            return;
        }
        // the lane-name row
        if (!tracks_[size_t(t)].engine.empty() && laneCount(t) < mt::kAutoLanes && e.x >= x + w - 2 - int(charW_ * 1.6f)) {
            juce::PopupMenu add;
            add.addSectionHeader("ADD AN AUTOMATION LANE: TRACK " + juce::String(t + 1));
            juce::Component::SafePointer<PatternGrid> sp(this);
            addParamItems(add, t, [sp, t](const std::string& id) { if (sp) sp->addLane(t, id); });
            add.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition());
            return;
        }
        const int f = fieldAt(t, e.x);
        if (right) showHeaderMenu(t, f);
        else {
            const int lf = f == Fv1 ? Fx1 : f == Fv2 ? Fx2 : f;
            selectLane(t, lf, e.mods.isShiftDown());
            if (lf == Fx1 || lf == Fx2) { cur_.field = lf + 1; repaint(); }  // the command lane and its value lane together
        }
        return;
    }
    Cursor c;
    if (!hitTest(e.getPosition(), c)) return;
    const int oldTrack = cur_.track;
    if (right) {
        if (!inSelection(c.track, c.field, c.row)) { hasSel_ = false; anchor_ = c; cur_ = c; }
        repaint();
        if (cur_.track != oldTrack && onTrackChanged) onTrackChanged();
        showCellMenu(c.track, c.field, c.row);
        return;
    }
    if (e.mods.isShiftDown()) {
        if (!hasSel_) { anchor_ = cur_; hasSel_ = true; }
    } else {
        hasSel_ = false;
        anchor_ = c;
    }
    cur_ = c;
    repaint();
    describeCursor();
    if (cur_.track != oldTrack && onTrackChanged) onTrackChanged();
}

void PatternGrid::mouseDrag(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu() || e.getMouseDownY() < headerH()) return;
    Cursor c;
    if (!hitTest(e.getPosition(), c)) return;
    if (c.track != cur_.track || c.row != cur_.row || c.field != cur_.field) {
        hasSel_ = true;
        cur_ = c;
        ensureVisible();
        repaint();
    }
}

void PatternGrid::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    if (e.mods.isShiftDown() || std::abs(w.deltaX) > std::abs(w.deltaY)) {
        const float d = std::abs(w.deltaX) > std::abs(w.deltaY) ? w.deltaX : w.deltaY;
        firstTrack_ = juce::jlimit(0, juce::jmax(0, int(tracks_.size()) - 1), firstTrack_ + (d < 0 ? 1 : -1));
    } else {
        const int rows = juce::jmax(1, int(std::abs(w.deltaY) * 12.f));
        firstRow_ = juce::jlimit(0, juce::jmax(0, pat_.length - visibleRows()), firstRow_ + (w.deltaY < 0 ? rows : -rows));
    }
    repaint();
}
